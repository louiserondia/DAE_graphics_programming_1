//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#include <software_rasterizer.h>
#include <scenes.h>
#include <type_traits>
using namespace gfx;

// =============================================================================
// Construction / Destruction
// =============================================================================
SoftwareRasterizer::SoftwareRasterizer(Context* const context)
	: Renderer(context)
{}

SoftwareRasterizer::~SoftwareRasterizer() = default;

// =============================================================================
// Public Functions
// =============================================================================
void SoftwareRasterizer::Render()
{
	assert(context_ && "Context not available!");

	SurfaceInfo& surface_info = context_->surface_info;

	std::fill_n(surface_info.pixel_buffer, surface_info.width * surface_info.height,
		SDL_MapRGB(surface_info.pixel_format_details, nullptr, uint32_t(.19f * 256), uint32_t(.21f * 256), uint32_t(.26f * 256))
	);

	//depth_buffer_.reserve
	//std::ranges::fill(depth_buffer_, kClearDepth);
	depth_buffer_.assign(surface_info.width * surface_info.height, kClearDepth);

	//return if no active scene
	Scene* scene{ context_->scene_manager->GetActiveScene() };
	if (!scene) return;

	const float aspect_ratio{ surface_info.width / float(surface_info.height) };
	const float tan_half_fov{ tanf(scene->camera.GetFovAngle() / 360.f * std::numbers::pi_v<float>) }; // /360 bc halved
	const Matrix view_matrix{ scene->camera.GetView() };
	const Matrix projection_matrix{ scene->camera.GetProjection(tan_half_fov, aspect_ratio) };
	const Matrix inv_view{ view_matrix.GetInverse() };
	const Matrix inv_proj{ projection_matrix.GetInverse() };

	const Factory<Primitive>& factory{ scene->primitives_factory };

	for (const SceneObject& object : scene->objects)
	{
		if (factory.Get(object.primitive_index)->type != PrimitiveType::kTriangleMesh) continue;

		std::unique_ptr<TriangleMesh> mesh{ factory.GetAs<TriangleMesh>(object.primitive_index)->CloneAs<TriangleMesh>() };
		const Matrix world_matrix{ object.instance_transformation.value_or(Matrix::CreateIdentity()) };
		TransformMesh(mesh.get(), world_matrix, inv_view, projection_matrix);

		uint32_t index_count{ uint32_t(mesh->indices.size()) };
		for (uint32_t index{}; index < index_count; index += 3)
		{
			Vertex vertex0{ mesh->vertices[mesh->indices[index]] };
			Vertex vertex1{ mesh->vertices[mesh->indices[index + 1]] };
			Vertex vertex2{ mesh->vertices[mesh->indices[index + 2]] };
			if (NotInFrustum(vertex0.position) || NotInFrustum(vertex1.position) || NotInFrustum(vertex2.position)) break;

			NdcToScreen(vertex0.position, surface_info.width, surface_info.height);
			NdcToScreen(vertex1.position, surface_info.width, surface_info.height);
			NdcToScreen(vertex2.position, surface_info.width, surface_info.height);

			RasterizeTriangle(vertex0, vertex1, vertex2, object.primitive_index, scene, mesh->cull_mode);
		}
	}

	// depth debug 
	if (context_->debug_params.visualization_mode == VisualizationMode::kDepth)
	{
		for (uint32_t py{ 0 }; py < surface_info.height; ++py)
		{
			for (uint32_t px{ 0 }; px < surface_info.width; ++px)
			{
				uint32_t pixel_idx{ px + py * surface_info.width };
				const float res{ powf(std::clamp(depth_buffer_[pixel_idx], 0.f, 1.f), 0.5f) };

				WritePixel(surface_info, pixel_idx, res, res, res);
			}
		}
	}
}

void SoftwareRasterizer::NdcToScreen(Vector4& position, uint32_t width, uint32_t height)
{
	position.x = (position.x + 1.f) / 2.f * width; // [-1, 1] -> [0, width]
	position.y = (1 - (position.y + 1.f) / 2.f) * height; // [-1, 1] -> [0, height] but mirrored (origin in top left corner)
}

void SoftwareRasterizer::RasterizeTriangle(const Vertex& v0, const Vertex& v1, const Vertex& v2,
	[[maybe_unused]] uint32_t object_id, [[maybe_unused]] const Scene* scene, CullMode cull_mode)
{
	SurfaceInfo& surface_info = context_->surface_info;

	const uint32_t min_x{ uint32_t(std::clamp(std::min({v0.position.x, v1.position.x, v2.position.x}), 0.f, float(surface_info.width))) };
	const uint32_t max_x{ uint32_t(std::clamp(std::max({v0.position.x, v1.position.x, v2.position.x}), 0.f, float(surface_info.width))) };
	const uint32_t min_y{ uint32_t(std::clamp(std::min({v0.position.y, v1.position.y, v2.position.y}), 0.f, float(surface_info.height))) };
	const uint32_t max_y{ uint32_t(std::clamp(std::max({v0.position.y, v1.position.y, v2.position.y}), 0.f, float(surface_info.height))) };

	for (uint32_t py{ min_y }; py < max_y; ++py)
	{
		for (uint32_t px{ min_x }; px < max_x; ++px)
		{
			uint32_t pixel_idx{ px + py * surface_info.width };

			if (context_->debug_params.show_bounding_boxes)
			{
				WritePixel(surface_info, pixel_idx, object_id & 1, object_id >> 1 & 1, object_id >> 2 & 1);
				continue;
			}

			const Vector2 pixel_pos{ px + 0.5f, py + 0.5f };
			RasterHitRecord hit{};

			if (PointInTriangle(v0, v1, v2, pixel_pos, cull_mode, hit))
			{
				ColorRgba color{ ColorRgba::White() };
				if (v0.color.has_value())
				{
					std::array colors{ *v0.color, *v1.color, *v2.color };
					color = InterpolateAttribute(colors, *hit.barycentric_coordinates);
				}

				// depth test
				std::array zs{ v0.position.z, v1.position.z, v2.position.z };
				float z{ InterpolateAttribute(zs, *hit.barycentric_coordinates) };
				if (z <= depth_buffer_[pixel_idx]) continue;
				else depth_buffer_[pixel_idx] = z;

				WritePixel(surface_info, pixel_idx, color);
			}
		}
	}
}

bool SoftwareRasterizer::PointInTriangle(const Vertex& v0, const Vertex& v1, const Vertex& v2,
	const Vector2& pixel, CullMode cull_mode, RasterHitRecord& hit_record)
{
	Vector2 pos0{ v0.position };
	Vector2 pos1{ v1.position };
	Vector2 pos2{ v2.position };

	Vector2 edge0{ pos1 - pos0 };
	Vector2 edge1{ pos2 - pos1 };
	Vector2 edge2{ pos0 - pos2 };
	float area{ Vector2::Cross(edge0, edge1) };

	switch (cull_mode)
	{
	case CullMode::kBackFaceCulling:
		if (area <= 0.f) return false;
		break;
	case CullMode::kFrontFaceCulling:
		if (area >= 0.f) return false;
		break;
	};
	const float c0{ Vector2::Cross(edge0, pixel - pos0) }; // v0, v1, p
	const float c1{ Vector2::Cross(edge1, pixel - pos1) }; // v1, v2, p
	const float c2{ Vector2::Cross(edge2, pixel - pos2) }; // v2, v0, p

	switch (cull_mode)
	{
	case CullMode::kBackFaceCulling:
		if (c0 <= 0.f || c1 <= 0.f || c2 <= 0.f) return false;
		break;
	case CullMode::kFrontFaceCulling:
		if (c0 >= 0.f || c1 >= 0.f || c2 >= 0.f) return false;
		break;
	case CullMode::kNoCulling:
		if (!((c0 <= 0.f && c1 <= 0.f && c2 <= 0.f) || (c0 >= 0.f && c1 >= 0.f && c2 >= 0.f))) return false;
	};

	const float u{ c2 / area }; // edge function opposite to the vertex divided by area
	const float v{ c0 / area };
	hit_record.barycentric_coordinates = Vector2{ u, v };
	return true;
}

void SoftwareRasterizer::TransformMesh(TriangleMesh* mesh, const Matrix& world_matrix, const Matrix& view_matrix, const Matrix& projection_matrix)
{
	// one wvp matrix to rule them all
	Matrix ring{ world_matrix * view_matrix * projection_matrix };

	for (Vertex& v : mesh->vertices)
	{
		v.position = ring.TransformPoint(v.position);
		v.position.x /= v.position.w;
		v.position.y /= v.position.w;
		v.position.z /= v.position.w;
	}
}

bool SoftwareRasterizer::NotInFrustum(const Vector4& ndc_position)
{
	return ndc_position.x < -1.f || ndc_position.x > 1.f
		|| ndc_position.y < -1.f || ndc_position.y > 1.f
		|| ndc_position.z < 0.f || ndc_position.z > 1.f;
}

template <typename T>
void SoftwareRasterizer::WritePixel(SurfaceInfo& surface_info, uint32_t pixel_idx, const T r, const T g, const T b)
{
	static_assert(std::is_constructible_v<T, uint8_t>, "T must be castable to uint8_t");
	//static_assert(std::is_convertible_v<T, uint8_t>, "T must be convertible to uint8_t");

	surface_info.pixel_buffer[pixel_idx] =
		SDL_MapRGB(surface_info.pixel_format_details, nullptr,
			uint8_t(r * 255), uint8_t(g * 255), uint8_t(b * 255));
}

void SoftwareRasterizer::WritePixel(SurfaceInfo& surface_info, uint32_t pixel_idx, const ColorRgba& color)
{
	surface_info.pixel_buffer[pixel_idx] =
		SDL_MapRGB(surface_info.pixel_format_details, nullptr,
			uint8_t(color.r * 255), uint8_t(color.g * 255), uint8_t(color.b * 255));
}

template<typename T>
static T SoftwareRasterizer::InterpolateAttribute(const std::array<T, 3> attributes,
	const Vector2& barycentric_coordinates)
{
	const float w = 1 - barycentric_coordinates.x - barycentric_coordinates.y;

	return attributes[0] * w
		+ attributes[1] * barycentric_coordinates.x
		+ attributes[2] * barycentric_coordinates.y;
}
