#include "AssetPack.h"
#include "AssetPath.h"

#include <windows.h>
#include <compressapi.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <mutex>
#include <random>
#include <stdexcept>
#include <unordered_map>

namespace CrashOut::AssetPack
{
    namespace
    {
        constexpr uint32_t PackMagic = 0x4B504F43u; // "COPK"
        constexpr uint32_t PackVersion = 1u;

        struct PackHeader
        {
            uint32_t magic = PackMagic;
            uint32_t version = PackVersion;
            uint32_t entryCount = 0;
            uint32_t keySeed = 0;
            uint64_t tocOffset = 0;
            uint64_t tocStoredSize = 0;
            uint64_t tocRawSize = 0;
            uint8_t tocCompressed = 0;
            uint8_t reserved[7]{};
        };
        static_assert(sizeof(PackHeader) == 48);

        struct TocEntry
        {
            uint64_t offset = 0;
            uint64_t rawSize = 0;
            uint64_t storedSize = 0;
            uint32_t index = 0;
            bool compressed = false;
        };

        std::string ToLowerAscii(std::string aText)
        {
            std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c)
            {
                return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
            });
            return aText;
        }

        std::string NormalizeString(const std::string& aRaw)
        {
            std::string out;
            out.reserve(aRaw.size());
            for (char ch : aRaw)
            {
                out.push_back(ch == '\\' ? '/' : ch);
            }
            out = ToLowerAscii(out);
            while (out.size() >= 2 && out[0] == '.' && out[1] == '/')
            {
                out.erase(0, 2);
            }
            while (!out.empty() && out.front() == '/')
            {
                out.erase(out.begin());
            }
            return out;
        }

        void XorBuffer(uint8_t* someData, size_t aSize, uint32_t aSeed, uint32_t aSalt)
        {
            uint32_t state = aSeed ^ (aSalt * 0x9E3779B9u) ^ 0xA5A5A5A5u;
            if (state == 0)
            {
                state = 0x13579BDFu;
            }
            for (size_t i = 0; i < aSize; ++i)
            {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                someData[i] ^= static_cast<uint8_t>(state & 0xFFu);
            }
        }

        bool CompressBuffer(const std::vector<uint8_t>& anInput, std::vector<uint8_t>& outCompressed)
        {
            if (anInput.empty())
            {
                return false;
            }
            COMPRESSOR_HANDLE compressor = nullptr;
            if (!CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &compressor))
            {
                return false;
            }
            SIZE_T compressedSize = 0;
            Compress(compressor, anInput.data(), anInput.size(), nullptr, 0, &compressedSize);
            if (compressedSize == 0 || compressedSize >= anInput.size())
            {
                CloseCompressor(compressor);
                return false;
            }
            outCompressed.resize(compressedSize);
            SIZE_T finalSize = 0;
            const BOOL ok = Compress(
                compressor,
                anInput.data(),
                anInput.size(),
                outCompressed.data(),
                outCompressed.size(),
                &finalSize);
            CloseCompressor(compressor);
            if (!ok || finalSize == 0 || finalSize >= anInput.size())
            {
                outCompressed.clear();
                return false;
            }
            outCompressed.resize(finalSize);
            return true;
        }

        bool DecompressBuffer(const std::vector<uint8_t>& anInput, uint64_t aRawSize, std::vector<uint8_t>& outRaw)
        {
            if (aRawSize == 0)
            {
                outRaw.clear();
                return true;
            }
            DECOMPRESSOR_HANDLE decompressor = nullptr;
            if (!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &decompressor))
            {
                return false;
            }
            outRaw.resize(static_cast<size_t>(aRawSize));
            SIZE_T outSize = 0;
            const BOOL ok = Decompress(
                decompressor,
                anInput.data(),
                anInput.size(),
                outRaw.data(),
                outRaw.size(),
                &outSize);
            CloseDecompressor(decompressor);
            if (!ok || outSize != aRawSize)
            {
                outRaw.clear();
                return false;
            }
            return true;
        }

        struct MountedState
        {
            std::mutex mutex;
            std::filesystem::path packPath;
            std::string rootPrefix;
            std::ifstream stream;
            uint32_t keySeed = 0;
            std::unordered_map<std::string, TocEntry> entries;
            bool mounted = false;
        };

        MountedState& State()
        {
            static MountedState locState;
            return locState;
        }

        std::string KeyFromPath(const std::filesystem::path& aPath, const std::string& aRootPrefix)
        {
            const auto generic = aPath.lexically_normal().generic_u8string();
            std::string norm = NormalizeString(std::string(generic.begin(), generic.end()));
            if (!aRootPrefix.empty() && norm.rfind(aRootPrefix, 0) == 0)
            {
                norm.erase(0, aRootPrefix.size());
                while (!norm.empty() && norm.front() == '/')
                {
                    norm.erase(norm.begin());
                }
            }
            return norm;
        }
    }

    std::string NormalizeKey(const std::filesystem::path& aPath)
    {
        std::string root;
        {
            std::lock_guard<std::mutex> lock(State().mutex);
            root = State().rootPrefix;
        }
        if (root.empty())
        {
            try
            {
                const auto exeDir = AssetPath(L"").generic_u8string();
                root = NormalizeString(std::string(exeDir.begin(), exeDir.end()));
                if (!root.empty() && root.back() != '/')
                {
                    root.push_back('/');
                }
            }
            catch (...) {}
        }
        return KeyFromPath(aPath, root);
    }

    std::string ShaderKey(const std::filesystem::path& aShaderPath, const char* anEntryPoint, const char* aTarget)
    {
        std::string key = NormalizeKey(aShaderPath);
        key.push_back('#');
        key += ToLowerAscii(anEntryPoint ? anEntryPoint : "main");
        key.push_back('#');
        key += ToLowerAscii(aTarget ? aTarget : "ps_5_0");
        return key;
    }

    bool Mount(const std::filesystem::path& aPackPath)
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        state.stream.close();
        state.entries.clear();
        state.mounted = false;

        std::ifstream file(aPackPath, std::ios::binary);
        if (!file)
        {
            return false;
        }

        PackHeader header{};
        if (!file.read(reinterpret_cast<char*>(&header), sizeof(header)))
        {
            return false;
        }
        if (header.magic != PackMagic || header.version != PackVersion)
        {
            return false;
        }

        std::vector<uint8_t> tocStored(static_cast<size_t>(header.tocStoredSize));
        file.seekg(static_cast<std::streamoff>(header.tocOffset), std::ios::beg);
        if (!file.read(reinterpret_cast<char*>(tocStored.data()), static_cast<std::streamsize>(tocStored.size())))
        {
            return false;
        }
        XorBuffer(tocStored.data(), tocStored.size(), header.keySeed, 0xFFFFFFFFu);

        std::vector<uint8_t> tocRaw;
        if (header.tocCompressed)
        {
            if (!DecompressBuffer(tocStored, header.tocRawSize, tocRaw))
            {
                return false;
            }
        }
        else
        {
            tocRaw = std::move(tocStored);
        }

        size_t cursor = 0;
        auto readBytes = [&](void* outDst, size_t aCount) -> bool
        {
            if (cursor + aCount > tocRaw.size())
            {
                return false;
            }
            std::memcpy(outDst, tocRaw.data() + cursor, aCount);
            cursor += aCount;
            return true;
        };

        std::unordered_map<std::string, TocEntry> parsed;
        parsed.reserve(header.entryCount);
        for (uint32_t i = 0; i < header.entryCount; ++i)
        {
            uint16_t keyLen = 0;
            if (!readBytes(&keyLen, sizeof(keyLen)))
            {
                return false;
            }
            if (cursor + keyLen > tocRaw.size())
            {
                return false;
            }
            std::string key(reinterpret_cast<const char*>(tocRaw.data() + cursor), keyLen);
            cursor += keyLen;

            TocEntry entry{};
            entry.index = i;
            uint8_t compFlag = 0;
            if (!readBytes(&entry.offset, sizeof(entry.offset)) ||
                !readBytes(&entry.rawSize, sizeof(entry.rawSize)) ||
                !readBytes(&entry.storedSize, sizeof(entry.storedSize)) ||
                !readBytes(&compFlag, sizeof(compFlag)))
            {
                return false;
            }
            entry.compressed = compFlag != 0;
            parsed.emplace(std::move(key), entry);
        }

        const auto parent = std::filesystem::absolute(aPackPath).parent_path().lexically_normal().generic_u8string();
        state.rootPrefix = NormalizeString(std::string(parent.begin(), parent.end()));
        if (!state.rootPrefix.empty() && state.rootPrefix.back() != '/')
        {
            state.rootPrefix.push_back('/');
        }
        state.packPath = aPackPath;
        state.keySeed = header.keySeed;
        state.stream = std::move(file);
        state.entries = std::move(parsed);
        state.mounted = true;
        return true;
    }

    void Unmount()
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        state.stream.close();
        state.entries.clear();
        state.rootPrefix.clear();
        state.packPath.clear();
        state.keySeed = 0;
        state.mounted = false;
    }

    bool IsMounted()
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        return state.mounted;
    }

    size_t GetEntryCount()
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        return state.entries.size();
    }

    bool Contains(const std::filesystem::path& aPath)
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!state.mounted)
        {
            return false;
        }
        return state.entries.contains(KeyFromPath(aPath, state.rootPrefix));
    }

    bool ReadBytes(const std::filesystem::path& aPath, std::vector<uint8_t>& outBytes)
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!state.mounted)
        {
            return false;
        }
        const std::string key = KeyFromPath(aPath, state.rootPrefix);
        auto it = state.entries.find(key);
        if (it == state.entries.end())
        {
            return false;
        }
        const TocEntry& entry = it->second;
        if (entry.rawSize == 0)
        {
            outBytes.clear();
            return true;
        }
        std::vector<uint8_t> stored(static_cast<size_t>(entry.storedSize));
        state.stream.clear();
        state.stream.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
        if (!state.stream.read(reinterpret_cast<char*>(stored.data()), static_cast<std::streamsize>(stored.size())))
        {
            return false;
        }
        XorBuffer(stored.data(), stored.size(), state.keySeed, entry.index);
        if (entry.compressed)
        {
            return DecompressBuffer(stored, entry.rawSize, outBytes);
        }
        outBytes = std::move(stored);
        return true;
    }

    std::optional<std::string> ReadText(const std::filesystem::path& aPath)
    {
        std::vector<uint8_t> bytes;
        if (!ReadBytes(aPath, bytes))
        {
            return std::nullopt;
        }
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

    bool ReadCompiledShader(
        const std::filesystem::path& aShaderPath,
        const char* anEntryPoint,
        const char* aTarget,
        std::vector<uint8_t>& outBytecode)
    {
        auto& state = State();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!state.mounted)
        {
            return false;
        }
        std::string key = KeyFromPath(aShaderPath, state.rootPrefix);
        key.push_back('#');
        key += ToLowerAscii(anEntryPoint ? anEntryPoint : "main");
        key.push_back('#');
        key += ToLowerAscii(aTarget ? aTarget : "ps_5_0");
        auto it = state.entries.find(key);
        if (it == state.entries.end())
        {
            return false;
        }
        const TocEntry& entry = it->second;
        std::vector<uint8_t> stored(static_cast<size_t>(entry.storedSize));
        state.stream.clear();
        state.stream.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
        if (!state.stream.read(reinterpret_cast<char*>(stored.data()), static_cast<std::streamsize>(stored.size())))
        {
            return false;
        }
        XorBuffer(stored.data(), stored.size(), state.keySeed, entry.index);
        if (entry.compressed)
        {
            return DecompressBuffer(stored, entry.rawSize, outBytecode);
        }
        outBytecode = std::move(stored);
        return true;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> LoadOrCompileShader(
        const std::filesystem::path& aShaderPath,
        const char* anEntryPoint,
        const char* aTarget,
        UINT someFlags,
        std::string* outDiagnostics)
    {
        std::vector<uint8_t> bytecode;
        if (ReadCompiledShader(aShaderPath, anEntryPoint, aTarget, bytecode) && !bytecode.empty())
        {
            Microsoft::WRL::ComPtr<ID3DBlob> blob;
            const HRESULT hr = D3DCreateBlob(bytecode.size(), blob.GetAddressOf());
            if (SUCCEEDED(hr) && blob)
            {
                std::memcpy(blob->GetBufferPointer(), bytecode.data(), bytecode.size());
                return blob;
            }
        }

        Microsoft::WRL::ComPtr<ID3DBlob> shaderBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;
        const auto fullPath = std::filesystem::absolute(aShaderPath);
        const HRESULT hr = D3DCompileFromFile(
            fullPath.c_str(),
            nullptr,
            D3D_COMPILE_STANDARD_FILE_INCLUDE,
            anEntryPoint,
            aTarget,
            someFlags,
            0,
            shaderBlob.GetAddressOf(),
            errorBlob.GetAddressOf());

        std::string diag;
        if (errorBlob)
        {
            diag.assign(
                static_cast<const char*>(errorBlob->GetBufferPointer()),
                errorBlob->GetBufferSize());
            if (!diag.empty() && diag.back() == '\0')
            {
                diag.pop_back();
            }
        }
        if (outDiagnostics)
        {
            *outDiagnostics = diag;
        }
        if (FAILED(hr))
        {
            throw std::runtime_error(
                "Shader compilation failed\nFile: " + fullPath.string() +
                "\nEntry: " + (anEntryPoint ? anEntryPoint : "") +
                "\nTarget: " + (aTarget ? aTarget : "") +
                "\n" + diag);
        }
        return shaderBlob;
    }

    std::vector<uint8_t> CompileShaderToBytecode(
        const std::filesystem::path& aShaderPath,
        const char* anEntryPoint,
        const char* aTarget,
        UINT someFlags)
    {
        Microsoft::WRL::ComPtr<ID3DBlob> shaderBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;
        const auto fullPath = std::filesystem::absolute(aShaderPath);
        const HRESULT hr = D3DCompileFromFile(
            fullPath.c_str(),
            nullptr,
            D3D_COMPILE_STANDARD_FILE_INCLUDE,
            anEntryPoint,
            aTarget,
            someFlags,
            0,
            shaderBlob.GetAddressOf(),
            errorBlob.GetAddressOf());
        if (FAILED(hr))
        {
            std::string diag;
            if (errorBlob)
            {
                diag.assign(
                    static_cast<const char*>(errorBlob->GetBufferPointer()),
                    errorBlob->GetBufferSize());
            }
            throw std::runtime_error(
                "Failed to compile shader for pack: " + fullPath.string() +
                " (" + (anEntryPoint ? anEntryPoint : "") + "): " + diag);
        }
        std::vector<uint8_t> result(shaderBlob->GetBufferSize());
        std::memcpy(result.data(), shaderBlob->GetBufferPointer(), result.size());
        return result;
    }

    void PackWriter::AddFile(const std::string& aLogicalPath, const std::filesystem::path& aDiskPath)
    {
        std::ifstream input(aDiskPath, std::ios::binary | std::ios::ate);
        if (!input)
        {
            throw std::runtime_error("Cannot open file for packing: " + aDiskPath.string());
        }
        const auto size = input.tellg();
        if (size < 0)
        {
            throw std::runtime_error("Cannot read file size: " + aDiskPath.string());
        }
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        input.seekg(0, std::ios::beg);
        if (size > 0 && !input.read(reinterpret_cast<char*>(bytes.data()), size))
        {
            throw std::runtime_error("Cannot read file for packing: " + aDiskPath.string());
        }
        AddBytes(aLogicalPath, bytes.data(), bytes.size());
    }

    void PackWriter::AddBytes(const std::string& aLogicalPath, const void* someData, size_t aSize)
    {
        const std::string key = NormalizeString(aLogicalPath);
        if (key.empty() || key.size() > 65535)
        {
            throw std::runtime_error("Invalid pack entry path: " + aLogicalPath);
        }
        std::vector<uint8_t> copy(aSize);
        if (aSize > 0 && someData)
        {
            std::memcpy(copy.data(), someData, aSize);
        }
        myEntries.push_back({ key, std::move(copy) });
    }

    void PackWriter::AddCompiledShader(
        const std::filesystem::path& aDiskPath,
        const std::string& aLogicalShaderPath,
        const char* anEntryPoint,
        const char* aTarget,
        UINT someFlags)
    {
        const auto bytecode = CompileShaderToBytecode(aDiskPath, anEntryPoint, aTarget, someFlags);
        std::string key = NormalizeString(aLogicalShaderPath);
        key.push_back('#');
        key += ToLowerAscii(anEntryPoint);
        key.push_back('#');
        key += ToLowerAscii(aTarget);
        AddBytes(key, bytecode.data(), bytecode.size());
    }

    PackWriter::Stats PackWriter::Write(const std::filesystem::path& anOutputPath) const
    {
        std::random_device rd;
        uint32_t seed = rd();
        if (seed == 0)
        {
            seed = 0x5F3759DFu;
        }

        PackHeader header{};
        header.entryCount = static_cast<uint32_t>(myEntries.size());
        header.keySeed = seed;

        std::ofstream out(anOutputPath, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            throw std::runtime_error("Cannot create pack file: " + anOutputPath.string());
        }
        out.write(reinterpret_cast<const char*>(&header), sizeof(header));

        Stats stats{};
        stats.entryCount = myEntries.size();

        std::vector<uint8_t> tocRaw;
        auto appendToc = [&](const void* someData, size_t aSize)
        {
            const auto* ptr = static_cast<const uint8_t*>(someData);
            tocRaw.insert(tocRaw.end(), ptr, ptr + aSize);
        };

        uint64_t offset = sizeof(header);
        for (uint32_t i = 0; i < static_cast<uint32_t>(myEntries.size()); ++i)
        {
            const auto& entry = myEntries[i];
            stats.rawBytes += entry.data.size();

            std::vector<uint8_t> stored;
            bool compressed = CompressBuffer(entry.data, stored);
            if (!compressed)
            {
                stored = entry.data;
            }
            XorBuffer(stored.data(), stored.size(), seed, i);

            if (!stored.empty())
            {
                out.write(reinterpret_cast<const char*>(stored.data()), static_cast<std::streamsize>(stored.size()));
            }

            const uint16_t keyLen = static_cast<uint16_t>(entry.key.size());
            const uint64_t rawSize = entry.data.size();
            const uint64_t storedSize = stored.size();
            const uint8_t compFlag = compressed ? 1 : 0;
            appendToc(&keyLen, sizeof(keyLen));
            appendToc(entry.key.data(), keyLen);
            appendToc(&offset, sizeof(offset));
            appendToc(&rawSize, sizeof(rawSize));
            appendToc(&storedSize, sizeof(storedSize));
            appendToc(&compFlag, sizeof(compFlag));
            offset += storedSize;
        }

        std::vector<uint8_t> tocStored;
        const bool tocComp = CompressBuffer(tocRaw, tocStored);
        if (!tocComp)
        {
            tocStored = tocRaw;
        }
        XorBuffer(tocStored.data(), tocStored.size(), seed, 0xFFFFFFFFu);

        header.tocOffset = offset;
        header.tocRawSize = tocRaw.size();
        header.tocStoredSize = tocStored.size();
        header.tocCompressed = tocComp ? 1 : 0;
        if (!tocStored.empty())
        {
            out.write(reinterpret_cast<const char*>(tocStored.data()), static_cast<std::streamsize>(tocStored.size()));
        }

        out.seekp(0, std::ios::beg);
        out.write(reinterpret_cast<const char*>(&header), sizeof(header));
        out.close();
        if (!out)
        {
            throw std::runtime_error("Failed writing pack file: " + anOutputPath.string());
        }
        stats.packBytes = offset + tocStored.size();
        return stats;
    }
}
