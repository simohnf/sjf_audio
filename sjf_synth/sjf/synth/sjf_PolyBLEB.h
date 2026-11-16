/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 23/11/2026.
//

#pragma once
#include <JuceHeader.h>

namespace sjf::synth{
struct PolyBLEP
{
public:
	forcedinline static float twoSamp(float p /* phase */, const float dt /* delta */)
	{
		// 1. Sample right AFTER the discontinuity (0 <= t < dt)
		if (p < dt) {
			const auto u = p / dt;
			return u + u - u * u - 1.0f;
		}
		// 2. Sample right BEFORE the discontinuity (1 - dt < t < 1)
		else if (p > 1.0f - dt) {
			const auto u  = (p - 1.0f) / dt;
			return u * u + u + u + 1.0f;
		}
		// 3. Anywhere else: zero correction
		return 0.0f;
	}

	forcedinline static float fourSamp(const float p /* phase */, const float dt /* delta */)
	{

		// 1. Two samples BEFORE wrap: [1 - 2*dt, 1 - dt)
		if (p >= 1.0f - 2.0f * dt && p < 1.0f - dt) {
			const auto u = (p - (1.0f - 2.0f * dt)) / dt;
			const auto u2 = u * u;
			return (u2 * u2) / 12.0f;
		}
		// 2. One sample BEFORE wrap: [1 - dt, 1.0f)
		else if (p >= 1.0f - dt) {
			const auto u = (p - (1.0f - dt)) / dt;
			const auto u2 = u * u;
			const auto u3 = u2 * u;
			const auto u4 = u2 * u2;
			return (-3.0f * u4 + 4.0f * u3 + 6.0f * u2 + 4.0f * u + 1.0f) / 12.0f;
		}

		// 3. One sample AFTER wrap: [0, dt)
		if (p < dt) {
			const auto u = p / dt;
			const auto u2 = u * u;
			const auto u3 = u2 * u;
			const auto u4 = u2 * u2;
			return (3.0f * u4 - 8.0f * u3 + 16.0f * u - 12.0f) / 12.0f;
		}
		// 4. Two samples AFTER wrap: [dt, 2*dt)
		else if (p < 2.0f * dt) {
			const auto u = (p - dt) / dt;
			const auto u2 = u * u;
			const auto u3 = u2 * u;
			const auto u4 = u2 * u2;
			return (-u4 + 4.0f * u3 - 6.0f * u2 + 4.0f * u - 1.0f) / 12.0f;
		}

		return 0.0f;
	}
};


struct PolyBLAMP
{
public:
	forcedinline static float twoSamp(const float p , const float dt )
	{
		if (p < dt)
		{
			const auto u = p / dt;
			const auto oneMinusU = 1.0f - u;

			return oneMinusU*oneMinusU*oneMinusU / 6.0f;
		}
		else if (p > 1.0f - dt)
		{
			const auto u = (p - (1 - dt)) / dt;

			return u*u*u / 6.0f;
		}
		else
		{
			return 0.0f;
		}
	}

	forcedinline static float fourSamp(const float p , const float dt )
	{
		// 1. Two samples BEFORE corner: [1 - 2*dt, 1 - dt)
		if (p >= 1.0f - 2.0f * dt && p < 1.0f - dt) {
			const auto u = (p - (1.0f - 2.0f * dt)) / dt;
			const auto u2 = u * u;
			return (u2 * u2 * u) / 120.0f;
		}
		// 2. One sample BEFORE corner: [1 - dt, 1.0)
		else if (p >= 1.0f - dt) {
			const auto u = (p - (1.0f - dt)) / dt;
			const auto u2 = u * u;
			const auto u3 = u2 * u;
			const auto u4 = u2 * u2;
			const auto u5 = u4 * u;
			return (-3.0f * u5 + 5.0f * u4 + 10.0f * u3 + 10.0f * u2 + 5.0f * u + 1.0f) / 120.0f;
		}

		// 3. One sample AFTER corner: [0, dt)
		if (p < dt) {
			const auto v = 1.0f - (p / dt);
			const auto v2 = v * v;
			const auto v3 = v2 * v;
			const auto v4 = v2 * v2;
			const auto v5 = v4 * v;
			return (-3.0f * v5 + 5.0f * v4 + 10.0f * v3 + 10.0f * v2 + 5.0f * v + 1.0f) / 120.0f;
		}
		// 4. Two samples AFTER corner: [dt, 2*dt)
		else if (p < 2.0f * dt) {
			const auto v = 1.0f - ((p - dt) / dt);
			const auto v2 = v * v;
			return (v2 * v2 * v) / 120.0f;
		}

		return 0.0f;
	}
};

}


