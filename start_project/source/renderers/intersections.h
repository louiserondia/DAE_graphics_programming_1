//==============================================================
//  Graphics Programming 1 (2026-2027)
//  Authors : Matthieu Delaere and Louise Rondia
//  Copyright (c) 2026 Matthieu Delaere. All rights reserved.
//==============================================================
#ifndef INTERSECTIONS_HEADER
#define INTERSECTIONS_HEADER

//--- Standard Includes ---
#include <cassert>

//--- Framework Includes ---
#include <primitives.h>
#include <matrix.h>

namespace gfx
{
	//--- Intersection Tests ---
	[[maybe_unused]]
	static bool HitTestSphere(const Sphere& sphere, const Ray& ray, RayHitRecord& hit_record, const bool ignore_hit_record = false)
	{
		const Vector3 sphere_to_ray{ ray.origin - sphere.origin };

		// ----- Analytical way -----

		const float a{ Vector3::Dot(ray.direction, ray.direction) };
		const float b{ Vector3::Dot(2 * ray.direction, sphere_to_ray) };
		const float c{ Vector3::Dot(sphere_to_ray, sphere_to_ray) - sphere.radius * sphere.radius };
		const float discri{ b * b - 4 * a * c };

		if (discri <= 0.f) return false; // fuck the tangent case

		const float t0{ (-b - sqrtf(discri)) / (2 * a) };
		const float t1{ (-b + sqrtf(discri)) / (2 * a) };


		// ----- Geometrical way -----

		//const float tca{ Vector3::Dot(dir_to_origin, ray.direction) };
		//const float od{ sqrtf(Vector3::Dot(dir_to_origin, dir_to_origin) - tca * tca) };
		//const float thc{ sqrtf(sphere.radius * sphere.radius - od * od) };

		//const float t0{ tca - thc };
		//const float t1{ tca + thc };

		if (!ignore_hit_record)
			hit_record.ray = ray;

		if (t0 > ray.min && t0 < ray.max)
			hit_record.t = t0;
		else if (t1 > ray.min && t1 < ray.max) // we're "inside" the sphere
			hit_record.t = t1;
		else
			return false;
		return true;
	}

	[[maybe_unused]]
	static bool HitTestPlane(const Plane& plane, const Ray& ray, RayHitRecord& hit_record, const bool ignore_hit_record = false)
	{
		const Vector3 ray_to_plane{ plane.origin - ray.origin };
		float division{ Vector3::Dot(ray.direction , plane.normal) };
		const float t{ Vector3::Dot(ray_to_plane, plane.normal) / std::min(division, std::numeric_limits<float>::min()) };


		if (t >= ray.min && t <= ray.max) {
			if (!ignore_hit_record) {
				hit_record.ray = ray;
				hit_record.t = t;
			}

			if (plane.half_extent.has_value()) // is finite
			{
				// with rotation
				const Vector3 point{ ray.origin + t * ray.direction };
				const Vector3 p{ point - plane.origin };
				const Vector3 b{ Vector3::Cross(plane.normal, plane.tangent) };
				const float t_prime{ Vector3::Dot(p, plane.tangent) };
				const float b_prime{ Vector3::Dot(p, b) };
				if (std::abs(t_prime) <= plane.half_extent->x
					&& std::abs(b_prime) <= plane.half_extent->y)
					return true;
				return false;
			}
			return true;
		}
		return false;
	}

	[[maybe_unused]]
	static bool HitTestTriangle(
		const Triangle& triangle, 
		const Ray& ray,
		RayHitRecord& hit_record, 
		const bool ignore_hit_record = false, 
		const bool cull_flag = false
	)
	{
		const Vector3 edge1{ triangle.v1 - triangle.v0 };
		const Vector3 edge2{ triangle.v2 - triangle.v0 };

		const Vector3 h{ Vector3::Cross(ray.direction, edge2) };
		const float det{ Vector3::Dot(edge1, h) };

		if (std::abs(det) < 1e-12f) return false;
		// cull
		switch (triangle.cull_mode) 
		{
		case CullMode::kBackFaceCulling:
			if (det <= 0.f && !cull_flag) return false;
			else if (det >= 0.f && cull_flag) return false;
			break;
		case CullMode::kFrontFaceCulling:
			if (det >= 0.f && !cull_flag) return false;
			else if (det <= 0.f && cull_flag) return false;
			break;
		default:
			break;
		}

		const float inv_det{ 1 / det };

		//test u
		const Vector3 dist{ ray.origin - triangle.v0 };
		const float u{ Vector3::Dot(dist, h) * inv_det };
		if (u < 0 || u > 1) return false;

		//test v
		const Vector3 q{ Vector3::Cross(dist, edge1) };
		const float v{ Vector3::Dot(ray.direction, q) * inv_det };
		if (v < 0 || (u + v) > 1) return false;

		//test t (bounded to the ray's valid interval)
		const float t{ Vector3::Dot(edge2, q) * inv_det };
		if (t < ray.min || t > ray.max) return false;

		//valid hit, store result
		if (!ignore_hit_record) {
			hit_record.t = t;
			hit_record.ray = ray;
			hit_record.barycentric_coordinates = Vector2{ u, v };
		}
		return true;
	}

	[[maybe_unused]]
	static float HitTestAABB(const AABB& aabb, const Ray& ray)
	{
		Vector3 bounds[2]{ aabb.min , aabb.max };

		float tmin{ (bounds[ray.sign[0]].x - ray.origin.x) * ray.inv_dir.x };
		float tmax{ (bounds[1 - ray.sign[0]].x - ray.origin.x) * ray.inv_dir.x };
		float tymin{ (bounds[ray.sign[1]].y - ray.origin.y) * ray.inv_dir.y };
		float tymax{ (bounds[1 - ray.sign[1]].y - ray.origin.y) * ray.inv_dir.y };

		if ((tmin > tymax) || (tymin > tmax)) return 1e30f;

		if (tymin > tmin) tmin = tymin;
		if (tymax < tmax) tmax = tymax;

		float tzmin{ (bounds[ray.sign[2]].z - ray.origin.z) * ray.inv_dir.z };
		float tzmax{ (bounds[1 - ray.sign[2]].z - ray.origin.z) * ray.inv_dir.z };

		return ((tmin <= tzmax) && (tzmin <= tmax)) ? tmin : 1e30f;

		//if ((tmin > tzmax) || (tzmin > tmax)) return false;
		//if (tzmin > tmin) tmin = tzmin;
		//if (tzmax < tmax) tmax = tzmax;
		//return true;
	}
}
#endif //INTERSECTIONS_HEADER