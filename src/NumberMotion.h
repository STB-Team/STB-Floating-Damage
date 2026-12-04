#pragma once
#include <algorithm>

namespace NumberMotion
{
	inline float EaseOut(float t) { return 1.f - (1.f - t) * (1.f - t); }
		// Сдвиг по анимации, доли пути «Путь числа»: x — к разбросу, y — вверх отрицательный.
		inline void Motion(int a_mode, float t, float& a_x, float& a_y, float& a_alpha)
		{
			a_x = 1.0f;
			a_alpha = t < 0.6f ? 1.0f : 1.0f - (t - 0.6f) / 0.4f;
			switch (a_mode) {
			case 1:  // на месте
				a_y = 0.0f;
				a_alpha = t < 0.7f ? 1.0f : 1.0f - (t - 0.7f) / 0.3f;
				break;
			case 2:  // ускорение вверх
				a_y = -1.5f * t * t;
				a_alpha = t < 0.7f ? 1.0f : 1.0f - (t - 0.7f) / 0.3f;
				break;
			case 3:  // подскок
				if (t < 0.1f)
					a_y = -0.35f * (t / 0.1f);
				else if (t < 0.22f)
					a_y = -0.35f + 0.15f * ((t - 0.1f) / 0.12f);
				else
					a_y = -0.2f - 0.8f * ((t - 0.22f) / 0.78f);
				a_alpha = t < 0.65f ? 1.0f : 1.0f - (t - 0.65f) / 0.35f;
				break;
			case 4:  // падение: вверх и вниз по дуге, в сторону разброса
				a_x = 1.5f * t;
				a_y = t < 0.3f ? -0.6f * EaseOut(t / 0.3f) : -0.6f + 1.2f * ((t - 0.3f) / 0.7f) * ((t - 0.3f) / 0.7f);
				a_alpha = t < 0.7f ? 1.0f : 1.0f - (t - 0.7f) / 0.3f;
				break;
			default:  // подъем
				a_y = -EaseOut(t);
				break;
			}
			a_alpha = std::clamp(a_alpha, 0.0f, 1.0f);
		}
}
