#pragma once

#include <vector>
#include <memory>
#include <unordered_map>

#if defined(BONES_ZIG_WORLD_PARTITION)
#include "../../../zig/world_partitionner.h"
#endif

class Light;
class MeshRenderer;

class WorldPartitionner
{
public:
	static void ClearWorld();
	static void RemoveMeshRenderer(MeshRenderer* meshRenderer);
	static void RemoveLight(Light* light);
	static void OnDrawGizmos();

	class Chunk
	{
	public:
		std::vector<Light*> lights;
		std::vector<MeshRenderer*> meshes;
		int meshCount = 0;
	};

#if defined(BONES_ZIG_WORLD_PARTITION)

	// The (x, y, z) -> Chunk* index lives in engine/zig/world_partitionner.zig.
	// The chunks themselves stay in C++, since they own Light/MeshRenderer
	// pointers, and are stored as the index payload.
	class Tree
	{
	public:
		static void Clear();
		static Chunk* GetOrCreateChunk(int x, int y, int z);
		static Chunk* FindChunk(int x, int y, int z);
		static int Count();
		static unsigned int Capacity();
		static bool EntryAt(unsigned int index, int& x, int& y, int& z, Chunk*& chunk);
	};

#else

	class ZNode
	{
	public:
		Chunk chunk;
	};

	class YNode
	{
	public:
		std::unordered_map<int, ZNode> children;
	};

	class XNode
	{
	public:
		std::unordered_map<int, YNode> children;
	};

	class Tree
	{
	public:
		static std::unordered_map<int, XNode> children;
	};

#endif

	static void ProcessMeshRenderer(MeshRenderer* meshRenderer);
	static void ProcessLight(Light* light);

private:
	static void DrawChunk(const Chunk& chunk, int x, int y, int z);
};
