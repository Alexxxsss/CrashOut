#pragma once

#include <cstdint>
#include <cstddef>
#include <DirectXCollision.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <memory>
#include "Animation/Animation.h"
namespace CrashOut { class GpuSkinning; struct SkinMatrix; }
class Renderer;
class Material;
struct MaterialComponent;

struct ModelPart
{
    std::string name;
    uint32_t firstIndex=0, indexCount=0, materialIndex=0;
    DirectX::XMFLOAT3 center{0,0,0};
};
struct ID3D11Buffer;
struct ID3D11ShaderResourceView;
struct ID3D11SamplerState;

struct VertexPosition
{
	VertexPosition(float x, float y, float z) : x(x), y(y), z(z) {}

	float x = 0;
	float y = 0;
	float z = 0;
};

struct VertexColour
{
	VertexColour(float r, float g, float b, float a) : r(r), g(g), b(b), a(a) {}

	float r = 0;
	float g = 0;
	float b = 0;
	float a = 0;
};

struct VertexTextureUV
{
	VertexTextureUV(float u, float v) : u(u), v(v) {}

	float u = 0;
	float v = 0;
};

struct VertexNormal
{
	VertexNormal(float x, float y, float z) : x(x), y(y), z(z) {}

	float x = 0;
	float y = 0;
	float z = 0;
};

struct Vertex
{
	VertexPosition position;
	VertexTextureUV texture;
	VertexNormal normal;
};

class Model
{
public:
	Model();
	virtual ~Model();

	void Init(Renderer* renderer);

	void Create(const std::string& path);
    void CreateProcedural(const std::vector<Vertex>& vertices,const std::vector<uint32_t>& indices);
	void Render(const CrashOut::Pose* pose = nullptr);
    void RenderPart(size_t part, const CrashOut::Pose* pose = nullptr);
    // The calling shader obtains per-instance data via SV_InstanceID.
    void RenderInstanced(uint32_t instanceCount);
    const std::vector<ModelPart>& GetParts() const { return myParts; }
    Material* ResolveMaterial(size_t part, const MaterialComponent* component) const;
    const std::string& GetMaterialName(size_t part) const;
    const CrashOut::Skeleton& GetSkeleton() const { return mySkeleton; }
    const std::vector<CrashOut::AnimationClip>& GetAnimations() const { return myAnimations; }
    bool HasSkeleton() const { return !mySkeleton.nodes.empty(); }
    // Local-space ray; direction must be normalized. Returns nearest triangle hit.
    bool Raycast(DirectX::FXMVECTOR origin, DirectX::FXMVECTOR direction, float& distance, size_t* part = nullptr, const CrashOut::Pose* pose = nullptr) const;
    DirectX::BoundingBox GetBounds() const { return myBounds; }
    // CPU bind-pose geometry shared by picking and static mesh colliders.
    const std::vector<DirectX::XMFLOAT3>& GetCollisionVertices() const { return myPickPositions; }
    const std::vector<uint32_t>& GetCollisionIndices() const { return myPickIndices; }

	Model(const Model&) = delete;
	Model& operator=(const Model&) = delete;

private:
    void CreateFbx(const std::string& path);
    void SkinVertices(const CrashOut::Pose& pose, std::vector<Vertex>& output) const;
    std::vector<CrashOut::SkinMatrix> BuildSkinPalette(const CrashOut::Pose& pose) const;
    void ResetSkinning();
    void RenderRange(uint32_t first, uint32_t count, const CrashOut::Pose* pose);
    std::vector<ModelPart> myParts;
    std::vector<std::shared_ptr<Material>> myImportedMaterials;
    std::vector<std::string> myMaterialNames;
    ID3D11Buffer* GetDrawVertexBuffer(const CrashOut::Pose* pose);
    CrashOut::Skeleton mySkeleton;
    std::vector<CrashOut::AnimationClip> myAnimations;
    std::vector<CrashOut::SkinBinding> myBindings;
    std::vector<std::vector<CrashOut::SkinInfluence>> myInfluences;
    std::vector<Vertex> mySourceVertices, myBindVertices, myDeformedVertices;
    std::unique_ptr<CrashOut::GpuSkinning> myGpuSkinning;
    CrashOut::Pose myCachedPose;
    Microsoft::WRL::ComPtr<ID3D11Buffer> myCpuSkinnedBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> CreateVertexBuffer(const std::vector<Vertex>& vertices);
	void CreateIndexBuffer(const std::vector<uint32_t>& indices);

	Microsoft::WRL::ComPtr<ID3D11Buffer> myIndexBuffer;
	Microsoft::WRL::ComPtr<ID3D11Buffer> myVertexBuffer;

    std::vector<DirectX::XMFLOAT3> myPickPositions;
    std::vector<uint32_t> myPickIndices;
    DirectX::BoundingBox myBounds{};

	uint32_t myIndexCount = 0;
	uint32_t myVertexCount = 0;

	Renderer* myRenderer = nullptr;
};