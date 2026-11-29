//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#ifndef MATERIALS_HEADER
#define MATERIALS_HEADER

//--- Standard Includes ---
#include <cassert>
#include <optional>

//--- Framework Includes ---
#include <vector2.h>
#include <vector3.h>
#include <color.h>
#include <brdfs.h>
#include <texture.h>
#include <factory.h>
#include <debug_views.h>
#include <math.h>

namespace gfx
{
	//--- Shading Input ---
	struct ShadingInput final
	{
		Vector3 view_direction{};
		Vector3 light_direction{};
		Vector3 world_normal{};
		Vector3 world_position{};
		Vector3 shadow_origin{};
		bool	is_indirect{};
		std::optional<Vector3> color{};
		std::optional<Vector3> world_tangent{};
		std::optional<Vector3> world_bitangent{};
		std::optional<Vector2> texture_coordinates{};
	};

	//--- Alpha Coverage ---
	enum class AlphaMode : uint8_t
	{
		kOpaque,
		kMask,
		kBlend
	};

	struct AlphaCoverageParams final
	{
		float cutoff{ 0.5f };
		AlphaMode mode{ AlphaMode::kOpaque };
	};

	//--- Material Parameters ---
	struct UnlitMaterialParams final
	{
		ColorRgba color{ ColorRgba::White() };
		std::optional<uint32_t> color_texture{};
		AlphaCoverageParams alpha_params{};
	};

	struct LambertMaterialParams final
	{
		ColorRgba diffuse_color{ ColorRgba::White() };
		float diffuse_reflectance{ 1.f };
		std::optional<uint32_t> diffuse_texture{};
		std::optional<uint32_t> normal_texture{};
		AlphaCoverageParams alpha_params{};
	};

	struct PbrMaterialParams final
	{
		ColorRgba albedo_color_factor{ ColorRgba::White() };
		float metallic_factor{ 0.f };
		float roughness_factor{ 1.f };
		float reflectance_factor{ 0.04f };
		float transmission_factor{ 0.f };
		float ior{ 1.5f };
		ColorRgba attenuation_color{ ColorRgba::White() };
		float attenuation_distance{ std::numeric_limits<float>::max() };
		float thickness_factor{ 0.f };
		std::optional<uint32_t> albedo_color_texture{};
		std::optional<uint32_t> metallic_roughness_texture{};
		std::optional<uint32_t> normal_texture{};
		std::optional<uint32_t> occlusion_texture{};
		std::optional<uint32_t> thickness_texture{};
		AlphaCoverageParams alpha_params{};
	};

	//--- Template Helper Functions ---
	// Use SFINAE for detecting if we have a normal map texture or not.
	template<typename T, typename = void>
	struct has_normal_texture : std::false_type {};

	template<typename T>
	struct has_normal_texture<T, std::void_t<decltype(std::declval<T>().normal_texture)>> :
		std::true_type {
	};

	template<typename ParamType>
	Vector3 SampleNormal(const ParamType& params, const ShadingInput& si,
		const Factory<Texture>& textures)
	{
		if constexpr (has_normal_texture<ParamType>::value)
		{
			if (params.normal_texture.has_value() && si.texture_coordinates.has_value()
				&& si.world_tangent.has_value() && si.world_bitangent.has_value())
			{
				Texture* normal_tex{ textures.Get(*params.normal_texture) };
				Vector3 tangent_normal{ normal_tex->SampleNormal(*si.texture_coordinates) };
				const Matrix tbn = Matrix(
					*si.world_tangent,
					*si.world_bitangent,
					si.world_normal,
					Vector3{});

				return tbn.TransformVector(tangent_normal).Normalized();
			}
		}
		return si.world_normal; // Default fallback.
	}

	//--- Surface Properties Data ---
	struct SurfaceProperties final
	{
		ColorRgba albedo{ ColorRgba::White() };
		ColorRgba f0{ ColorRgba(.04f, .04f, .04f) };
		ColorRgba emissive{ ColorRgba::Black() };
		ColorRgba attenuation_color{ ColorRgba::White() };
		Vector3 shading_normal{};
		float roughness{ 1.f };
		float metallic{ 0.f };
		float reflectance{ 0.f };
		float transmission{ 0.f };
		float ior{ 1.5f };
		float occlusion{ 1.f };
		float attenuation_distance{ std::numeric_limits<float>::max() };
		float thickness{ 0.f };
		AlphaCoverageParams alpha_params{};
	};


	//--- Material Templating ---
	class Material
	{
	public:
		//--- Constructors & Destructor ---
		Material() = default;
		virtual ~Material() = default;
		Material(const Material&) = default;
		Material& operator=(const Material&) = default;
		Material(Material&&) = default;
		Material& operator=(Material&&) = default;

		//--- Pure Virtual Functions ---
		[[nodiscard]] virtual SurfaceProperties GetSurfaceProperties(const ShadingInput& si,
			const Factory<Texture>& textures) const = 0;
		[[nodiscard]] virtual ColorRgba Shade(const ShadingInput& si,
			const SurfaceProperties& sp) const = 0;
		[[nodiscard]] virtual AlphaMode GetAlphaMode() const = 0;
	};

	template<typename ParamType>
	class MaterialTemplate : public Material
	{
	protected:
		ParamType params_;

	public:
		//--- Constructors & Destructor ---
		MaterialTemplate() = default;
		explicit MaterialTemplate(const ParamType& params) : params_(params) {}
		explicit MaterialTemplate(ParamType&& params) : params_(std::move(params)) {}

		//--- Public Functions ---
		[[nodiscard]] const ParamType& GetParams() const { return params_; }
		[[nodiscard]] AlphaMode GetAlphaMode() const override
		{
			return params_.alpha_params.mode;
		}

		//--- Pure Virtual Functions ---
		[[nodiscard]] SurfaceProperties GetSurfaceProperties(const ShadingInput& si,
			const Factory<Texture>& textures) const override = 0;
		[[nodiscard]] ColorRgba Shade(const ShadingInput& si,
			const SurfaceProperties& sp) const override = 0;
	};

	//--- Materials ---
	class UnlitMaterial final : public MaterialTemplate<UnlitMaterialParams>
	{
	public:
		//--- Constructors ---
		UnlitMaterial() = default;
		explicit UnlitMaterial(const UnlitMaterialParams& params) : MaterialTemplate(params) {}
		explicit UnlitMaterial(UnlitMaterialParams&& params) : MaterialTemplate(std::move(params)) {}

		//--- Overrides ---
		[[nodiscard]] SurfaceProperties GetSurfaceProperties(const ShadingInput& si,
			const Factory<Texture>& textures) const override
		{
			//TODO
			assert(false && "Not Implemented");
			(void)si; (void)textures;
			return {};
		}

		[[nodiscard]] ColorRgba Shade(const ShadingInput& input,
			const SurfaceProperties& surface) const override
		{
			//TODO
			assert(false && "Not Implemented");
			(void)input; (void)surface;
			return {};
		}
	};

	class LambertMaterial final : public MaterialTemplate<LambertMaterialParams>
	{
	public:
		//--- Constructors ---
		LambertMaterial() = default;
		explicit LambertMaterial(const LambertMaterialParams& params) : MaterialTemplate(params) {}
		explicit LambertMaterial(LambertMaterialParams&& params) : MaterialTemplate(std::move(params)) {}

		//--- Overrides ---
		[[nodiscard]] SurfaceProperties GetSurfaceProperties(const ShadingInput& si, const Factory<Texture>& textures) const override
		{
			(void)si;
			(void)textures;

			SurfaceProperties sp{};

			sp.albedo = params_.diffuse_color;
			sp.shading_normal = si.world_normal;
			return sp;
		}

		[[nodiscard]] ColorRgba Shade(const ShadingInput& si, const SurfaceProperties& sp) const override
		{
			(void)si;

			return Lambert(params_.diffuse_reflectance, sp.albedo);
		}
	};

	class PbrMaterial final : public MaterialTemplate<PbrMaterialParams>
	{
	public:
		//--- Constructors ---
		PbrMaterial() = default;
		explicit PbrMaterial(const PbrMaterialParams& params) : MaterialTemplate(params) {}
		explicit PbrMaterial(PbrMaterialParams&& params) : MaterialTemplate(std::move(params)) {}

		//--- Overrides ---
		[[nodiscard]] SurfaceProperties GetSurfaceProperties(const ShadingInput& si,
			const Factory<Texture>& textures) const override
		{
			SurfaceProperties surface = {};
			surface.metallic = params_.metallic_factor;
			surface.roughness = params_.roughness_factor;
			surface.albedo = params_.albedo_color_factor;
			surface.reflectance = params_.reflectance_factor;
			surface.transmission = params_.transmission_factor;
			surface.ior = params_.ior;

			if (si.texture_coordinates.has_value())
			{
				if (params_.metallic_roughness_texture.has_value())
				{
					const Texture* tex = textures.Get(params_.metallic_roughness_texture.value());
					const ColorRgba mr = tex->Sample(si.texture_coordinates.value());
					surface.roughness *= mr.g;
					surface.metallic *= mr.b;
				}
				if (params_.albedo_color_texture.has_value())
				{
					const Texture* tex = textures.Get(params_.albedo_color_texture.value());
					const ColorRgba sample = tex->Sample(si.texture_coordinates.value());
					surface.albedo *= (tex->IsSrgb() ? sample.ToLinear() : sample);
				}
				if (params_.occlusion_texture.has_value())
				{
					const Texture* tex = textures.Get(params_.occlusion_texture.value());
					surface.occlusion = tex->Sample(si.texture_coordinates.value()).r;
				}
			}

			// Base reflectivity: f0 from IOR (physically correct Fresnel at normal incidence)
			// Default to dielectric (non-metal) value of 0.04 if IOR is not specified. With default
			// IOR of 1.5 the result is also 0.04 -> f0 = ((1.5 - 1) / (1.5 + 1))^2 = 0.04.
			const float f0_dielectric = ((surface.ior - 1.f) / (surface.ior + 1.f))
				* ((surface.ior - 1.f) / (surface.ior + 1.f));
			surface.f0 = ColorRgba(f0_dielectric, f0_dielectric, f0_dielectric);
			surface.f0 = ColorRgba::Lerp(surface.f0, surface.albedo, surface.metallic);
			surface.shading_normal = SampleNormal(params_, si, textures);
			surface.alpha_params = params_.alpha_params;
			return surface;
			//==================//
			//const float r{ (params_.ior - 1.f) / (params_.ior + 1.f) };
			//const float f0_dielectric{ r * r };

			//SurfaceProperties sp{

			//	.albedo = params_.albedo_color_factor,
			//	.attenuation_color = params_.attenuation_color,
			//	.shading_normal = SampleNormal(params_, si, textures),
			//	.roughness = params_.roughness_factor,
			//	.metallic = params_.metallic_factor,
			//	.reflectance = params_.reflectance_factor,
			//	.transmission = params_.transmission_factor,
			//	.ior = params_.ior,
			//	.attenuation_distance = params_.attenuation_distance,
			//	.thickness = params_.thickness_factor,
			//	.alpha_params = params_.alpha_params
			//};

			////if constexpr (has_normal_texture<ParamType>::value) // change for albedo?!
			//if (params_.albedo_color_texture.has_value())
			//{
			//	Texture* albedo_tex{ textures.Get(params_.albedo_color_texture.value()) };
			//	const ColorRgba sample{ albedo_tex->Sample(si.texture_coordinates.value()) };
			//	sp.albedo = albedo_tex->IsSrgb() ? sample.ToLinear() : sample;
			//}
			//if (params_.metallic_roughness_texture.has_value())
			//{
			//	Texture* rm_tex{ textures.Get(params_.metallic_roughness_texture.value()) };
			//	const ColorRgba sample{ rm_tex->Sample(si.texture_coordinates.value()) };
			//	sp.roughness = rm_tex->IsSrgb() ? sample.ToLinear().g : sample.g;
			//	sp.metallic = rm_tex->IsSrgb() ? sample.ToLinear().b : sample.b;
			//}

			//sp.f0 = ColorRgba::Lerp(f0_dielectric, sp.albedo, sp.metallic);
			//sp.roughness = std::max(sp.roughness, 0.05f);

			//return sp;
		}

		[[nodiscard]] ColorRgba Shade(const ShadingInput& si,
			const SurfaceProperties& sp) const override
		{
			const float v_dot_n{ Vector3::Dot(si.view_direction, si.world_normal) };
			const float l_dot_n{ Vector3::Dot(si.light_direction, si.world_normal) };

			if (v_dot_n <= 0.f || l_dot_n <= 0.f) return ColorRgba{};

			Vector3 half_vector{ (si.view_direction + si.light_direction) };
			if (half_vector != Vector3{}) half_vector.Normalize();

			// Cook Torrence

			const float D{ NormalDistribution_GGX(si.world_normal, half_vector, sp.roughness) };
			const ColorRgba F{ FresnelFunction_Schlick(half_vector, si.view_direction, sp.f0) };
			const float G{ GeometryFunction_Smith(si.world_normal, si.view_direction, si.light_direction, sp.roughness, si.is_indirect) };

			float denominator{ (4 * v_dot_n * l_dot_n) };

			//maybe can delete the max here
			ColorRgba specular{ (D * F * G) / std::max(denominator, 0.0001f) };

			//fraction of light that goes into diffuse lobe (schlick give how much bounces of the surface, rest enters the material)
			// if metal, electrons absorb all of it so kd is 0
			ColorRgba kd{ (ColorRgba::White() - F) * (1.f - sp.metallic) };

			return Lambert(kd, sp.albedo) + specular;
		}
	};
}
#endif //MATERIALS_HEADER

// rho = albedo = kd (diffuse coef = how the matte material reflects between 0 and 1) * cd (difuse color)
// divide by PI to get Lambert BRDF = diffuse reflectance (how much incoming light it reflects diffusely), here same in every direction

// half vector
// (view dir + light direction (from point to source)) / |view dir + light dir|

// PBR Cook Torrance BRDF
// (D * F * G) / (4 * Dot(view, normal) * Dot(light, normal)) 

// 𝐷, Normal Distribution Function -> How many microfacets point in right direction ?
// 𝐹, Fresnel Function -> How reflective are the microfacets ?
// 𝐺, Geometry Function -> How much shadowing and m

// for D (Normal Distribution) : Trowbridge-Reitz GGX
// roughness^4 / ( pi * ( Dot(normal, halfvector)² * (roughness^4 - 1) + 1)^2 )

// Fresnel : Schlick's approx
// F0 + (𝟏 − F0) * (𝟏 − Dot(halfvector, view dir) )^5
// F0 = (metalness == 0) ? (0.04, 0.04, 0.04) : albedo

// Geometry funtion : Schlick GGX
// Dot(normal, view) / Dot(normal, view) * (1 - k) + k
// k = rougness remapped, depends on direct ot indirect light but we use direct here
// k_direct = (roughness + 1)^2 / 8
// k_indirect = roughness^2 / 2

// smith
// Cook_Torrence(normal, view, k) * Cook_Torrence(normal, light, k)
// view to calculate shadowing and light to calculate masking
