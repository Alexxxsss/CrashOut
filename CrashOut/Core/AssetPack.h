#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <d3d11.h>
#include <wrl/client.h>

namespace CrashOut::AssetPack
{
    // Converts any relative or executable-root path into a lowercase forward-slash pack key.
    std::string NormalizeKey(const std::filesystem::path& aPath);
    std::string ShaderKey(const std::filesystem::path& aShaderPath, const char* anEntryPoint, const char* aTarget);

    // Runtime reader (thread-safe). When mounted, loaders read from the pack transparently.
    bool Mount(const std::filesystem::path& aPackPath);
    void Unmount();
    bool IsMounted();
    size_t GetEntryCount();

    bool Contains(const std::filesystem::path& aPath);
    bool ReadBytes(const std::filesystem::path& aPath, std::vector<uint8_t>& outBytes);
    std::optional<std::string> ReadText(const std::filesystem::path& aPath);
    bool ReadCompiledShader(
        const std::filesystem::path& aShaderPath,
        const char* anEntryPoint,
        const char* aTarget,
        std::vector<uint8_t>& outBytecode);

    // Loads precompiled shader bytecode from the mounted pack if present;
    // otherwise compiles the HLSL file from disk (used in Editor / unpackaged runs).
    Microsoft::WRL::ComPtr<ID3DBlob> LoadOrCompileShader(
        const std::filesystem::path& aShaderPath,
        const char* anEntryPoint,
        const char* aTarget,
        UINT someFlags,
        std::string* outDiagnostics = nullptr);

    // Compiles an HLSL file from disk into raw DXBC bytecode.
    std::vector<uint8_t> CompileShaderToBytecode(
        const std::filesystem::path& aShaderPath,
        const char* anEntryPoint,
        const char* aTarget,
        UINT someFlags);

    // Build-time writer that compresses (XPRESS_HUFF) and XOR-obfuscates blobs + TOC.
    class PackWriter
    {
    public:
        void AddFile(const std::string& aLogicalPath, const std::filesystem::path& aDiskPath);
        void AddBytes(const std::string& aLogicalPath, const void* someData, size_t aSize);
        void AddCompiledShader(
            const std::filesystem::path& aDiskPath,
            const std::string& aLogicalShaderPath,
            const char* anEntryPoint,
            const char* aTarget,
            UINT someFlags);

        // Writes the final .pak file. Returns total raw bytes vs written pack bytes.
        struct Stats
        {
            size_t entryCount = 0;
            uint64_t rawBytes = 0;
            uint64_t packBytes = 0;
        };
        Stats Write(const std::filesystem::path& anOutputPath) const;

    private:
        struct PendingEntry
        {
            std::string key;
            std::vector<uint8_t> data;
        };
        std::vector<PendingEntry> myEntries;
    };
}
