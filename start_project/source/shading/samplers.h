//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere & Louise Rondia
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#ifndef SAMPLERS_HEADER
#define SAMPLERS_HEADER

//--- Standard Includes ---
#include <cassert>
#include <numbers>

//--- Framework Includes ---
#include <vector2.h>
#include <vector3.h>
#include <color.h>
#include <materials.h>

namespace gfx
{

	struct HemisphereSample
	{
		Vector3 direction{};
		float pdf{}; // probablity density of that direction
	};

	//static HemisphereSample UniformSampleHemisphere(const Vector3& normal, uint32_t seed);
	//static HemisphereSample CosineSampleHemisphere(const Vector3& normal, uint32_t seed);

	// lowbias32 hash by Chris Wellons
	// nullprogram.com/blog/2018/07/31
	[[maybe_unused]]
	static uint32_t LowBias(uint32_t h)
	{
		h ^= h >> 16; h *= 0x7feb352du;
		h ^= h >> 15; h *= 0x846ca68bu;
		h ^= h >> 16;
		return h;
	}

	[[maybe_unused]]
	static float HashToFloat(const uint32_t h)
	{
		return static_cast<float>(h >> 8) * (1.0f / 16777216.f);
	}

	[[maybe_unused]]
	static float NextFloat(uint32_t& h)
	{
		h = LowBias(h);
		return HashToFloat(h);
	}

	[[maybe_unused]]
	static Vector3 LocalToWorld(const Vector3& local_dir, const Vector3& normal)
	{
		Vector3 world_up{ 1.f, 0.f, 0.f };
		//if (Vector3::Dot(world_up, normal) > 0.999f) 
		if (abs(normal.x) > 0.9f)
			world_up = Vector3{ 0.f, 1.f, 0.f };

		Vector3 tangent{ Vector3::Cross(normal, world_up).Normalized() };
		Vector3 bitangent{ Vector3::Cross(normal, tangent).Normalized() };
		Matrix ONB{ tangent, bitangent, normal, Vector3{} };
		return ONB.TransformVector(local_dir);
	}

	[[maybe_unused]]
	static float PdfUniformHemisphere(const Vector3& normal, const Vector3& light_dir)
	{
		const float pi{ static_cast<float>(std::numbers::pi) };
		const float dot{ Vector3::Dot(normal, light_dir) };

		if (dot < 0.f) return 0.f;
		return 1 / (2 * pi);
	}

	[[maybe_unused]]
	static float PdfCosineHemisphere(const Vector3& normal, const Vector3& light_dir)
	{
		const float pi{ static_cast<float>(std::numbers::pi) };
		const float dot{ Vector3::Dot(normal, light_dir) };

		if (dot < 0.f) return 0.f;
		return dot / pi;
	}

	[[maybe_unused]]
	static float PdfGGXHemisphere(const Vector3& normal, const Vector3& view_dir, const Vector3& light_dir, const float roughness)
	{
		const Vector3 half_vector{ (view_dir + light_dir).Normalized() };

		const float n_dot_h{ Vector3::Dot(normal, half_vector) };
		const float v_dot_h{ Vector3::Dot(view_dir, half_vector) };

		if (v_dot_h < 0.001f || n_dot_h < 0.001f) return 0.f;
		return (NormalDistribution_GGX(normal, half_vector, roughness) * n_dot_h) / (4 * v_dot_h);
	}


	[[maybe_unused]]
	static HemisphereSample SampleUniformHemisphere(const Vector3& normal, uint32_t& hash_state)
	{
		const float u1{ NextFloat(hash_state) };
		const float u2{ NextFloat(hash_state) };

		// cos_theta = u2
		const float sin_theta{ sqrt((1 - u2 * u2)) };
		const float pi{ static_cast<float>(std::numbers::pi) };
		const float phi{ 2 * pi * u1 };

		const Vector3 local_sample_dir{ sin_theta * cos(phi), sin_theta * sin(phi), u2 };
		const Vector3 sample_direction{ LocalToWorld(local_sample_dir, normal).Normalized() };

		return HemisphereSample{
			.direction = sample_direction,
			.pdf = PdfUniformHemisphere(normal, sample_direction) };
	} // question says in the slide to not reduce ourselves, but in the slide ao formula looks more opti by simplifying p

	// faire fonction pour f (weight)

	[[maybe_unused]]
	static HemisphereSample SampleCosineHemisphere(const Vector3& normal, uint32_t& hash_state)
	{
		const float u1{ NextFloat(hash_state) };
		const float u2{ NextFloat(hash_state) };

		const float cos_theta{ sqrt(1 - u2) };
		const float sin_theta{ sqrt(u2) };
		const float pi{ static_cast<float>(std::numbers::pi) };
		const float phi{ 2 * pi * u1 };

		Vector3 local_sample_dir{ sin_theta * cos(phi), sin_theta * sin(phi), cos_theta };
		const Vector3 sample_direction{ LocalToWorld(local_sample_dir, normal).Normalized() };

		return HemisphereSample{
			.direction = sample_direction,
			.pdf = PdfCosineHemisphere(normal, sample_direction) };
	}

	[[maybe_unused]]
	static HemisphereSample SampleGGXHemisphere(const Vector3& normal, const Vector3& view_dir, const float roughness, uint32_t& hash_state)
	{
		const float a{ roughness * roughness };
		const float a2{ a * a };


		const float u1{ NextFloat(hash_state) };
		const float u2{ NextFloat(hash_state) };

		const float cos_theta_h{ sqrt((1 - u2) / (1 + (a2 - 1) * u2)) };
		//const float sin_theta_h{ sqrt(1 - cos_theta_h * cos_theta_h) };
		const float sin_theta_h{ sqrt(std::max(1 - cos_theta_h * cos_theta_h, 0.f)) };
		const float pi{ static_cast<float>(std::numbers::pi) };
		const float phi{ 2 * pi * u1 };

		Vector3 local_h{ sin_theta_h * cos(phi), sin_theta_h * sin(phi), cos_theta_h };
		const Vector3 half_vector{ LocalToWorld(local_h, normal).Normalized() };

		const Vector3& sample_direction_reflected{ Vector3::Reflect(-view_dir, half_vector).Normalized() };
		return HemisphereSample{
			.direction = sample_direction_reflected,
			.pdf = PdfGGXHemisphere(normal, view_dir, sample_direction_reflected, roughness) };
	}

	[[maybe_unused]]
	static float SpecularProbability(const ShadingInput& si, const SurfaceProperties& sp)
	{
		const float fresnel{ FresnelFunction_Schlick(si.world_normal, si.view_direction, sp.f0).r };
		const float probability{ std::clamp(fresnel, 0.05f, 0.95f) };
		return std::lerp(probability, 1.f, sp.metallic); // verify metallic
	}

	[[maybe_unused]]
	static float PdfSpecularOrDiffuse(const ShadingInput& si, const SurfaceProperties& sp, const Vector3& light_dir)
	{
		// we checked normal/half_vector and view_dir/half_vector befpre, here normal and light_dir
		if (Vector3::Dot(si.world_normal, light_dir) < 0.f) return 0.f;

		const float probability{ SpecularProbability(si, sp) };
		return probability * PdfGGXHemisphere(si.world_normal, si.view_direction, light_dir, sp.roughness) + (1 - probability) * PdfCosineHemisphere(si.world_normal, light_dir);
	}

	[[maybe_unused]]
	static HemisphereSample SampleSpecularOrDiffuse(const ShadingInput& si, const SurfaceProperties& sp, uint32_t& hash_state)
	{

		const float probability{ SpecularProbability(si, sp) };
		const float coin{ NextFloat(hash_state) };
		Vector3 sample_dir{
			coin < probability ?
			SampleGGXHemisphere(si.world_normal, si.view_direction, sp.roughness, hash_state).direction :
			SampleCosineHemisphere(si.world_normal, hash_state).direction
		};

		//if (Vector3::Dot(si.world_normal, sample_dir) <= 0.f)
		//	return HemisphereSample{ .direction = sample_dir, .pdf = 0.f };

		return HemisphereSample{
			.direction = sample_dir,
			.pdf = PdfSpecularOrDiffuse(si, sp, sample_dir)
		};
	}

	[[maybe_unused]]
	static BounceSample SampleReflectOrRefract(const ShadingInput& si, const SurfaceProperties& sp, MediumState& medium, uint32_t& hash_state)
	{
		Vector3 incoming_light_dir{ -si.light_direction };
		const float coin{ NextFloat(hash_state) };
		Vector3 normal{ si.world_normal };
		if (Vector3::Dot(normal, incoming_light_dir) > 0.f)
			normal = -normal;

		float fresnel{};

		if (SoftwarePathTracer::IsThinWalled(sp))
		{
			fresnel = FresnelFunction_Schlick(normal, si.view_direction, sp.f0).r;
			if (coin < fresnel)
			{
				return BounceSample{
					.direction = Vector3::Reflect(si.view_direction, si.world_normal),
					.color_weight = ColorRgba::White()
				};
			}
			return BounceSample{
				.direction = incoming_light_dir,
				.color_weight = sp.albedo
			};
		}

		const float eta{ medium.inside ? sp.ior : 1 / sp.ior };//??
		const Vector3 refracted{ Vector3::Refract(incoming_light_dir, si.world_normal, eta) };

		//total internal reflection
		bool is_tir{ refracted.SqrMagnitude() < 0.001f };
		Vector3 schlick_dir{ si.view_direction };

		if (is_tir)
			fresnel = 1.f;
		else if (medium.inside)
			fresnel = FresnelFunction_Schlick(normal, refracted, sp.f0).r;


		if (coin < fresnel) // includes tir with fresnel = 1
		{
			if (medium.attenuation_distance == std::numeric_limits<float>::max())
				medium.attenuation_distance = 0.001f;
			return BounceSample{
				.direction = Vector3::Reflect(si.view_direction, si.world_normal),
				.color_weight = ColorRgba::White()
			};
		}

		medium.inside = !medium.inside;
		medium.attenuation_color = sp.albedo;

		if (!medium.inside)
		{
			medium.attenuation_color = ColorRgba::White();
			medium.attenuation_distance = std::numeric_limits<float>::max();
		} 

		// stor or clear att color and dist

		return BounceSample{
			.direction = refracted,
			.color_weight = sp.albedo
		};

	}

}

#endif