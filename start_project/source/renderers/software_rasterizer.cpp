//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#include <software_rasterizer.h>
#include <scenes.h>
#include <type_traits>
#include <numeric>
using namespace gfx;

// =============================================================================
// Construction / Destruction
// =============================================================================
SoftwareRasterizer::SoftwareRasterizer(Context* const context)
	: Renderer(context)
{
}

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

	depth_buffer_.assign(surface_info.width * surface_info.height, kClearDepth);

	Scene* scene{ context_->scene_manager->GetActiveScene() };
	if (!scene) return;

	const float aspect_ratio{ surface_info.width / float(surface_info.height) };
	const float tan_half_fov{ tanf(scene->camera.GetFovAngle() / 360.f * std::numbers::pi_v<float>) }; // /360 bc halved
	const Matrix view_matrix{ scene->camera.GetView() };
	const Matrix projection_matrix{ scene->camera.GetProjection(tan_half_fov, aspect_ratio) };
	inv_view = view_matrix.GetInverse();
	inv_proj = projection_matrix.GetInverse();
	cam_pos = scene->camera.GetPosition();

	const Factory<Primitive>& factory{ scene->primitives_factory };

	std::vector<size_t> sorted_indices(scene->objects.size());
	std::iota(sorted_indices.begin(), sorted_indices.end(), 0);

	auto split = std::partition(sorted_indices.begin(), sorted_indices.end(), [scene](size_t idx) {
		const SceneObject& obj{ scene->objects[idx] };
		Material* material{ scene->materials_factory.Get(obj.material_index) };

		return material->GetAlphaMode() == AlphaMode::kOpaque;
		});

	std::sort(split, sorted_indices.end(), [this, scene](size_t a, size_t b) {
		const SceneObject& obj_a{ scene->objects[a] };
		const SceneObject& obj_b{ scene->objects[b] };
		if (obj_a.instance_transformation.has_value() && obj_b.instance_transformation.has_value())
		{
			Vector3 trans_a{ obj_a.instance_transformation.value().GetTranslation() };
			Vector3 trans_b{ obj_b.instance_transformation.value().GetTranslation() };
			return (trans_a - cam_pos).SqrMagnitude() > (trans_b - cam_pos).SqrMagnitude();
		}
		return true;
		});

	for (auto it{ sorted_indices.begin() }; it != sorted_indices.end(); it++)
	{
		const SceneObject& object{ scene->objects[*it] };
		if (factory.Get(object.primitive_index)->type != PrimitiveType::kTriangleMesh) continue;


		std::unique_ptr<TriangleMesh> mesh{ factory.GetAs<TriangleMesh>(object.primitive_index)->CloneAs<TriangleMesh>() };
		const Matrix world_matrix{ object.instance_transformation.value_or(Matrix::CreateIdentity()) };
		TransformMesh(mesh.get(), world_matrix, view_matrix, projection_matrix);

		bool is_strip{ mesh->primitive_topology == PrimitiveTopology::kTriangleStrip };
		size_t index_count{ is_strip ? mesh->indices.size() - 2 : uint32_t(mesh->indices.size()) };
		uint32_t step{ is_strip ? 1u : 3u };
		for (uint32_t index{}; index < index_count; index += step)
		{
			Vertex vertex0{ mesh->vertices[mesh->indices[index]] };
			Vertex vertex1{ mesh->vertices[mesh->indices[index + 1]] };
			Vertex vertex2{ mesh->vertices[mesh->indices[index + 2]] };
			if (NotInFrustum(vertex0.position) || NotInFrustum(vertex1.position) || NotInFrustum(vertex2.position)) continue;

			if (is_strip && (index & 1) == 1) // odd has to be flipped
			{
				std::swap(vertex1, vertex2);
			}

			NdcToScreen(vertex0.position, surface_info.width, surface_info.height);
			NdcToScreen(vertex1.position, surface_info.width, surface_info.height);
			NdcToScreen(vertex2.position, surface_info.width, surface_info.height);

			bool is_opaque{ it < split };
			RasterizeTriangle(vertex0, vertex1, vertex2, object.primitive_index, scene, mesh->cull_mode, is_opaque);
		}
	}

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

void SoftwareRasterizer::RasterizeTriangle(const Vertex& v0, const Vertex& v1, const Vertex& v2,
	[[maybe_unused]] uint32_t object_id, [[maybe_unused]] const Scene* scene, CullMode cull_mode, bool is_opaque_pass)
{
	(void)is_opaque_pass;
	SurfaceInfo& surface_info = context_->surface_info;
	const uint32_t width{ surface_info.width };
	const uint32_t height{ surface_info.height };

	const float left{ std::min({ v0.position.x, v1.position.x, v2.position.x }) };
	const float right{ std::max({ v0.position.x, v1.position.x, v2.position.x }) };
	const float top{ std::min({ v0.position.y, v1.position.y, v2.position.y }) };
	const float bottom{ std::max({ v0.position.y, v1.position.y, v2.position.y }) };

	const uint32_t min_x{ uint32_t(std::clamp(std::floor(left), 0.f, float(width))) };
	const uint32_t max_x{ uint32_t(std::clamp(std::ceil(right), 0.f, float(width))) };
	const uint32_t min_y{ uint32_t(std::clamp(std::floor(top), 0.f, float(height))) };
	const uint32_t max_y{ uint32_t(std::clamp(std::ceil(bottom), 0.f, float(height))) };

	for (uint32_t py{ min_y }; py < max_y; ++py)
	{
		for (uint32_t px{ min_x }; px < max_x; ++px)
		{
			uint32_t pixel_idx{ px + py * width };

			if (context_->debug_params.show_bounding_boxes)
			{
				WritePixel(surface_info, pixel_idx, object_id & 1, object_id >> 1 & 1, object_id >> 2 & 1);
				continue;
			}

			const Vector2 pixel_pos{ px + 0.5f, py + 0.5f };
			RasterHitRecord hit{};

			if (PointInTriangle(v0, v1, v2, pixel_pos, cull_mode, hit))
			{
				// depth test
				std::array zs{ v0.position.z, v1.position.z, v2.position.z };
				float z{ InterpolateAttribute(zs, *hit.barycentric_coordinates, std::nullopt) };
				if (z <= depth_buffer_[pixel_idx]) continue;

				std::array<float, 3> vertex_depths{ v0.position.w, v1.position.w, v2.position.w };
				float interp_depth_w{ InterpolateAttribute<float>(
					{ 1.f / v0.position.w, 1.f / v1.position.w, 1.f / v2.position.w }, *hit.barycentric_coordinates) };

				ShadingInput si;
				InterpolateAllAttributes(v0, v1, v2, hit, vertex_depths, 1.f / interp_depth_w, si);

				const Vector3 world_pos{ GetWorldPositionFromDepth(z, px, py, width, height, inv_proj, inv_view) };
				si.world_position = world_pos;
				si.view_direction = (cam_pos - world_pos).Normalized();

				std::optional<ColorRgba> color{ ShadeFragment(si, object_id, scene) };

				if (color == std::nullopt) continue;

				// transparent pass, we blend the stored current pixel to the fragment with the alpha
				if (!is_opaque_pass && color.value().a < 1.f) 
				{
					uint8_t r, g, b;
					SDL_GetRGB(surface_info.pixel_buffer[pixel_idx], context_->surface_info.pixel_format_details, nullptr, &r, &g, &b);
					ColorRgba dst{ float(r) / 255, float(g) / 255 , float(b) / 255 };
					dst = dst.ToLinear();
					ColorRgba src{ color.value().ToLinear() };
					color = src * color.value().a + dst * (1 - color.value().a);
					color = color.value().ToSrgb();
				}

				depth_buffer_[pixel_idx] = z;
				WritePixel(surface_info, pixel_idx, color.value());
			}
		}
	}
}

std::optional<ColorRgba> SoftwareRasterizer::ShadeFragment(ShadingInput& si, uint32_t object_id, const Scene* scene)
{

	if (context_->debug_params.visualization_mode == VisualizationMode::kNormals)
	{
		return (si.world_normal + Vector3{ 1, 1, 1 }) / 2;
	}
	if (context_->debug_params.visualization_mode == VisualizationMode::kUV)
	{
		if (!si.texture_coordinates.has_value()) return ColorRgba::White();
		return ColorRgba{ si.texture_coordinates->x, si.texture_coordinates->y, 0.f };
	}

	const SceneObject& object{ scene->objects[object_id] };
	Material* material{ scene->materials_factory.Get(object.material_index) };
	SurfaceProperties sp{ material->GetSurfaceProperties(si, scene->textures_factory) };

	if (sp.alpha_params.mode == AlphaMode::kMask && sp.albedo.a < sp.alpha_params.cutoff)
		return std::nullopt;

	if (dynamic_cast<UnlitMaterial*>(material))
		return material->Shade(si, sp).ToSrgb();

	si.world_normal = sp.shading_normal;
	ColorRgba color{};
	for (const Light* light : scene->lights_factory.GetAllOfType<Light>())
	{
		if (light->type == LightType::kDirectional)
			si.light_direction = -light->direction;
		else if (light->type == LightType::kPoint)
			si.light_direction = light->direction - si.world_position;

		si.world_normal = sp.shading_normal;

		float cos_theta{ Vector3::Dot(si.world_normal, si.light_direction) };
		if (cos_theta <= 0.f) continue;

		ColorRgba radiance{ CalculateRadiance(light, si.world_position) };
		auto brdf = material->Shade(si, sp);
		color += radiance * cos_theta * brdf * sp.occlusion;
	}
	color = color.Tonemap(context_->debug_params.tone_map_operator);
	color = color.ToSrgb();
	if (material->GetAlphaMode() == AlphaMode::kBlend)
		color.a = sp.albedo.a;
	return color;
}


[[nodiscard]]
ColorRgba SoftwareRasterizer::CalculateRadiance(const Light* light, const Vector3& world_position) const
{
	switch (light->type)
	{
	case LightType::kPoint:
	{
		const float dist_square{ (world_position - light->origin).SqrMagnitude() };

		return light->color * (light->intensity / dist_square);
	}
	case LightType::kDirectional:
		return light->color * light->intensity;
	default:
		return ColorRgba{};
	}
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

void SoftwareRasterizer::TransformMesh(TriangleMesh* mesh, const Matrix& world_matrix, const Matrix& view_matrix, const Matrix& projection_matrix)
{
	// one wvp matrix to rule them all
	Matrix ring{ world_matrix * view_matrix * projection_matrix };

	for (Vertex& v : mesh->vertices)
	{
		v.position = ring.TransformPoint(v.position);
		v.position.x /= v.position.w;
		v.position.y /= v.position.w;
		v.position.z /= v.position.w; //every axis except for w

		if (v.normal.has_value())
			v.normal = world_matrix.TransformNormal(*v.normal);
		if (v.tangent.has_value())
			v.tangent = world_matrix.TransformVector(*v.tangent);
		if (v.bitangent.has_value())
			v.bitangent = world_matrix.TransformVector(*v.bitangent);
	}
}

template<typename T>
static T SoftwareRasterizer::InterpolateAttribute(const std::array<T, 3> attributes,
	const Vector2& barycentric_coordinates,
	const std::optional<std::array<float, 3>>& depths,
	float inv_interp_depth_w
)
{
	const float w = 1 - barycentric_coordinates.x - barycentric_coordinates.y;

	if (depths.has_value())
	{
		return ((attributes[0] / depths.value()[0]) * w
			+ (attributes[1] / depths.value()[1]) * barycentric_coordinates.x
			+ (attributes[2] / depths.value()[2]) * barycentric_coordinates.y) * inv_interp_depth_w;
	}
	else {
		return attributes[0] * w
			+ attributes[1] * barycentric_coordinates.x
			+ attributes[2] * barycentric_coordinates.y;
	}
}

void SoftwareRasterizer::InterpolateAllAttributes(
	const Vertex& v0, const Vertex& v1, const Vertex& v2,
	const RasterHitRecord& hit,
	const std::optional<std::array<float, 3>> vertex_depths,
	float inv_interp_depth_w,
	ShadingInput& si)
{
	(void)inv_interp_depth_w;
	if (!hit.barycentric_coordinates.has_value())
		return;

	si.world_normal = InterpolateAttribute<Vector3>(
		{ v0.position, v1.position, v2.position },
		*hit.barycentric_coordinates, vertex_depths, inv_interp_depth_w);

	if (v0.color.has_value() && v1.color.has_value() && v2.color.has_value())
	{
		si.color = InterpolateAttribute<Vector3>(
			{ *v0.color, *v1.color, *v2.color },
			*hit.barycentric_coordinates, vertex_depths, inv_interp_depth_w);
	}
	else
		si.color = Vector3{ 1.f, 1.f, 1.f };

	if (v0.texture_coordinates.has_value() && v1.texture_coordinates.has_value() && v2.texture_coordinates.has_value())
	{
		si.texture_coordinates = InterpolateAttribute<Vector2>(
			{ *v0.texture_coordinates, *v1.texture_coordinates, *v2.texture_coordinates },
			*hit.barycentric_coordinates, vertex_depths, inv_interp_depth_w);
	}
	if (v0.normal.has_value() && v1.normal.has_value() && v2.normal.has_value())
	{
		si.world_normal = InterpolateAttribute<Vector3>(
			{ *v0.normal, *v1.normal, *v2.normal },
			*hit.barycentric_coordinates, vertex_depths, inv_interp_depth_w).Normalized();
	}
	if (v0.tangent.has_value() && v1.tangent.has_value() && v2.tangent.has_value())
	{
		si.world_tangent = InterpolateAttribute<Vector3>(
			{ *v0.tangent, *v1.tangent, *v2.tangent },
			*hit.barycentric_coordinates, vertex_depths, inv_interp_depth_w).Normalized();
	}
	if (v0.bitangent.has_value() && v1.bitangent.has_value() && v2.bitangent.has_value())
	{
		si.world_bitangent = InterpolateAttribute<Vector3>(
			{ *v0.bitangent, *v1.bitangent, *v2.bitangent },
			*hit.barycentric_coordinates, vertex_depths, inv_interp_depth_w).Normalized();
	}
}

Vector3 SoftwareRasterizer::GetWorldPositionFromDepth(
	float depth,
	int px, int py,
	uint32_t screen_width, uint32_t screen_height,
	const Matrix& inv_proj, const Matrix& inv_view
)
{
	Vector4 ndc{ float(px), float(py), depth, 1.f };
	ScreenToNdc(ndc, screen_width, screen_height);

	Vector4 view{ inv_proj.TransformPoint(ndc) };
	view /= view.w;
	Vector3 world{ inv_view.TransformPoint(view) };

	return world;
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

	if (area == 0.f) return false;

	const float c0{ Vector2::Cross(edge0, pixel - pos0) };
	const float c1{ Vector2::Cross(edge1, pixel - pos1) };
	const float c2{ Vector2::Cross(edge2, pixel - pos2) };

	const float sign{ area > 0.f ? 1.f : -1.f };
	auto inside = [sign](float cross, const Vector2& edge)
		{
			const bool top_left{ edge.y * sign < 0.f || edge.y == 0.f && edge.x * sign > 0.f };
			return cross * sign > 0.f || (cross == 0.f && top_left);
		};

	if (!inside(c0, edge0) || !inside(c1, edge1) || !inside(c2, edge2)) return false;

	switch (cull_mode)
	{
	case CullMode::kBackFaceCulling:
		if (area <= 0.f) return false;
		break;
	case CullMode::kFrontFaceCulling:
		if (area >= 0.f) return false;
		break;
	};

	const float u{ c2 / area }; // edge function opposite to the vertex divided by area
	const float v{ c0 / area };
	hit_record.barycentric_coordinates = Vector2{ u, v };
	return true;
}

bool SoftwareRasterizer::NotInFrustum(const Vector4& ndc_position)
{
	return ndc_position.x < -1.f || ndc_position.x > 1.f
		|| ndc_position.y < -1.f || ndc_position.y > 1.f
		|| ndc_position.z < 0.f || ndc_position.z > 1.f;
}

void SoftwareRasterizer::NdcToScreen(Vector4& position, uint32_t width, uint32_t height)
{
	position.x = (position.x + 1.f) / 2.f * width; // [-1, 1] -> [0, width]
	position.y = (1 - (position.y + 1.f) / 2.f) * height; // [-1, 1] -> [0, height] but mirrored (origin in top left corner)
}

void SoftwareRasterizer::ScreenToNdc(Vector4& position, uint32_t width, uint32_t height)
{
	position.x = ((position.x + 0.5f) / width) * 2 - 1; // [0, width] -> [-1, 1]
	position.y = (1.f - ((position.y + 0.5f) / height)) * 2 - 1; // [0, height] -> [-1, 1] but mirrored (origin in top left corner)
}
