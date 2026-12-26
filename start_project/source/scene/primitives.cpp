//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere and Louise Rondia
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#include <primitives.h>
#include <numeric>
#include <iostream>
#include <cmath>
using namespace gfx;

//--- Primitives AABB Updates ---

void Sphere::UpdateAABB()
{
	//TODO
}

void Triangle::UpdateAABB()
{
	bounding_box = AABB{};
	bounding_box.value().ExpandToInclude(v0);
	bounding_box.value().ExpandToInclude(v1);
	bounding_box.value().ExpandToInclude(v2);

}

AABB GetAABB(const Vector3& v0, const Vector3& v1, const Vector3& v2)
{
	AABB aabb{};
	aabb.ExpandToInclude(v0);
	aabb.ExpandToInclude(v1);
	aabb.ExpandToInclude(v2);
	return aabb;
}

Vector4 Triangle::GetCentroid()
{
	return Vector4{ (v0.x + v1.x + v2.x) / 3, (v0.y + v1.y + v2.y) / 3, (v0.z + v1.z + v2.z) / 3, 1.f };
}


// bvh_tri_indices is the array of indices of the triangles, sorted by node, 
// we run through the indices of parent node and split them in two temporary arrays
// then replace the values in the original
// we also create the new aabb for the children, 
// not just divided in 2 but adjsted to the new set of triangles

[[maybe_unused]]
static float EvaluateSah(
	BVHNode& node,
	uint8_t axis, float pos,
	std::vector<std::pair<Vector4, AABB>>& triangles,
	std::vector<uint32_t>& bvh_tri_indices
)
{
	AABB left_box;
	AABB right_box;
	int left_count{};
	int right_count{};

	for (uint32_t i{}; i < node.tri_count; ++i)
	{
		auto& triangle{ triangles[bvh_tri_indices[node.first_tri + i]] };
		if (triangle.first[axis] < pos)
		{
			left_count++;
			left_box.ExpandToInclude(triangle.second);
		}
		else
		{
			right_count++;
			right_box.ExpandToInclude(triangle.second);
		}
	}
	if (!left_count || !right_count) return 1e30f;
	float cost = left_count * left_box.Area() + right_count * right_box.Area();
	return cost > 0 ? cost : 1e30f;
}

constexpr int BINS{ 8 };
constexpr int PLANES{ BINS - 1 };

struct Bin
{
	AABB bounds;
	int tri_count{};
};

// Find best split using bins! O(n)
static float FindBestSplitPlane(
	BVHNode& node,
	uint8_t& split_axis, float& split_pos,
	std::vector<std::pair<Vector4, AABB>>& triangles,
	std::vector<uint32_t>& bvh_tri_indices
)
{
	float best_cost{ 1e30f };

	for (uint8_t axis{}; axis < 3; ++axis)
	{
		float bounds_min = 1e30f, bounds_max = -1e30f;

		for (uint32_t i = 0; i < node.tri_count; i++)
		{
			auto& triangle{ triangles[bvh_tri_indices[node.first_tri + i]] }; // pair of v4 and aabb
			bounds_min = std::min(bounds_min, triangle.first[axis]);
			bounds_max = std::max(bounds_max, triangle.first[axis]);
		}
		if (bounds_min == bounds_max) continue;

		Bin bin[BINS];
		const float scale{ BINS / (bounds_max - bounds_min) };

		for (uint32_t i{}; i < node.tri_count; ++i)
		{
			auto& triangle{ triangles[bvh_tri_indices[node.first_tri + i]] }; // pair of v4 and aabb
			int bin_index{ std::min(PLANES, int((triangle.first[axis] - bounds_min) * scale)) };
			bin[bin_index].tri_count++;
			bin[bin_index].bounds.ExpandToInclude(triangle.second);
		}

		float left_area[PLANES], right_area[PLANES];
		int left_count[PLANES], right_count[PLANES];

		AABB left_box;
		AABB right_box;
		int left_sum{};
		int right_sum{};

		for (int i{}; i < PLANES; ++i)
		{
			left_sum += bin[i].tri_count;
			left_count[i] = left_sum;
			left_box.ExpandToInclude(bin[i].bounds);
			left_area[i] = left_box.Area();

			const int ri{ PLANES - i };
			right_sum += bin[ri].tri_count;
			right_count[ri - 1] = right_sum;
			right_box.ExpandToInclude(bin[ri].bounds);
			right_area[ri - 1] = right_box.Area();
		}

		const float inv_scale{ (bounds_max - bounds_min) / BINS };
		for (int i{}; i < PLANES; ++i)
		{
			float plane_cost{ left_count[i] * left_area[i] + right_count[i] * right_area[i] };
			if (!left_count[i] || !right_count[i])
				continue;
			if (plane_cost < best_cost)
			{
				split_axis = axis;
				split_pos = bounds_min + inv_scale * (i + 1);
				best_cost = plane_cost;
			}
		}
	}

	return best_cost;

	// Find best split without bins! O(n^2)
	/*
	for (uint32_t i{}; i < node.tri_count; ++i)
	{
		for (uint8_t axis{}; axis < 3; ++axis)
		{
			auto& triangle{ triangles[bvh_tri_indices[node.first_tri + i]] }; // pair of v4 and aabb
			float candidate_pos{ triangle.first[axis] };
			float cost{ EvaluateSah(node, axis, candidate_pos, triangles, bvh_tri_indices) };
			if (cost < best_cost)
			{
				split_pos = candidate_pos;
				split_axis = axis;
				best_cost = cost;
			}
		}
	}
	return best_cost;
	*/
}

static void BVH(
	uint32_t node_index,

	std::vector<BVHNode>& tree,
	std::vector<std::pair<Vector4, AABB>>& triangles,
	std::vector<uint32_t>& bvh_tri_indices,
	int depth
)
{
	BVHNode& node{ tree[node_index] };

	// 0. end condition
	if (node.IsLeafBySize())
		return;

	BVHNode left{};
	BVHNode right{};

	// 1. find best axis to cut, and where on it
	uint8_t split_axis{};
	float split_pos{ 0.f };
	float best_cost{ FindBestSplitPlane(node, split_axis, split_pos, triangles, bvh_tri_indices) };

	if (best_cost >= node.Cost()) return;

	// 2. sort indices -> centroid on the left or right of the split
	uint32_t boundary_index{ node.first_tri };
	const uint32_t end{ node.first_tri + node.tri_count };
	for (uint32_t index{ node.first_tri }; index < end; ++index)
	{
		const auto& [tri_centroid, tri_bounds] { triangles[bvh_tri_indices[index]] };

		if (tri_centroid[split_axis] < split_pos) // left
		{
			std::swap(bvh_tri_indices[boundary_index], bvh_tri_indices[index]); // pass vector to modify values directly there
			++boundary_index;
			left.bounds.ExpandToInclude(tri_bounds);
		}
		else
		{
			right.bounds.ExpandToInclude(tri_bounds);
		}
	}

	// 3. set children nodes' variables
	left.first_tri = node.first_tri;
	left.tri_count = boundary_index - node.first_tri;
	right.first_tri = left.first_tri + left.tri_count;
	right.tri_count = node.tri_count - left.tri_count;

	// prevents overflow due to float precision fake balanced bins (in reality one is empty)
	if (!left.tri_count || left.tri_count == node.tri_count) return;

	// 4. add nodes to tree
	uint32_t left_tree_pos{ uint32_t(tree.size()) };
	node.left_child = left_tree_pos;

	tree.push_back(left);
	tree.push_back(right);

	// 5. call for children
	BVH(left_tree_pos, tree, triangles, bvh_tri_indices, depth + 1);
	BVH(left_tree_pos + 1, tree, triangles, bvh_tri_indices, depth + 1);
}
// careful !! im sending the index of the node and not the node ref because ref can be invalidated during pushback !

void TriangleMesh::UpdateAABB()
{
	size_t count{ indices.size() / 3 };
	bvh_tri_indices.resize(count);
	std::iota(bvh_tri_indices.begin(), bvh_tri_indices.end(), 0); // could push back in loop
	std::vector<std::pair<Vector4, AABB>> triangles(count);

	bool is_strip{ primitive_topology == PrimitiveTopology::kTriangleStrip };
	size_t index_count{ is_strip ? indices.size() - 2 : indices.size() };
	uint32_t step{ is_strip ? 1u : 3u };
	for (uint32_t i{}; i < index_count; i += step)
	{
		Triangle t{
			vertices[indices[i]].position,
			vertices[indices[i + 1]].position,
			vertices[indices[i + 2]].position
		};

		t.UpdateAABB();
		triangles.at(i / 3) = std::make_pair(t.GetCentroid(), t.bounding_box.value());
		bounding_box.value().ExpandToInclude(triangles[i / 3].second);
	}

	// building the tree  
	BVHNode root{};
	root.bounds = bounding_box.value();
	root.first_tri = 0;
	root.tri_count = uint32_t(count);

	bvh_nodes.push_back(root);

	BVH(0, bvh_nodes, triangles, bvh_tri_indices, 0);
}

//--- AABB ---

void AABB::UpdateAABBPerVertex(const Vector3& pos)
{
	min.x = std::min(pos.x, min.x);
	min.y = std::min(pos.y, min.y);
	min.z = std::min(pos.z, min.z);

	max.x = std::max(pos.x, max.x);
	max.y = std::max(pos.y, max.y);
	max.z = std::max(pos.z, max.z);
}

void AABB::UpdateAABBPerVertex(const Vertex& vertex)
{
	min.x = std::min(vertex.position.x, min.x);
	min.y = std::min(vertex.position.y, min.y);
	min.z = std::min(vertex.position.z, min.z);

	max.x = std::max(vertex.position.x, max.x);
	max.y = std::max(vertex.position.y, max.y);
	max.z = std::max(vertex.position.z, max.z);
}

void AABB::ExpandToInclude(const Vector4& point)
{
	ExpandToInclude(Vector3{ point });
}

void AABB::ExpandToInclude(const Vector3& point)
{
	min = Vector3::Min(min, point);
	max = Vector3::Max(max, point);
}

void AABB::ExpandToInclude(const AABB& other)
{
	min = Vector3::Min(min, other.min);
	max = Vector3::Max(max, other.max);
}

bool AABB::Contains(const Vector3& point) const
{
	return point.x >= min.x && point.x <= max.x &&
		point.y >= min.y && point.y <= max.y &&
		point.z >= min.z && point.z <= max.z;
}

bool AABB::Overlaps(const AABB& other) const
{
	return min.x <= other.max.x && max.x >= other.min.x &&
		min.y <= other.max.y && max.y >= other.min.y &&
		min.z <= other.max.z && max.z >= other.min.z;
}

Vector3 AABB::GetCenter() const
{
	return { (min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f };
}

Vector3 AABB::GetSize() const
{
	return max - min;
	//return { max.x - min.x, max.y - min.y, max.z - min.z };
}

float AABB::Area() const
{
	const Vector3 size{ GetSize() };
	return size.x * size.y + size.y * size.z + size.z * size.x;
	//return size.x * size.y * size.z;
}

bool AABB::IsValid() const
{
	return min.x <= max.x && min.y <= max.y && min.z <= max.z;
}