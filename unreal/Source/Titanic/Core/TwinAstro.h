// 해와 달과 별의 방향. 엔진 없이 컴파일된다 (Tools/night/astro_test.cpp 가 따로 빌드해 확인한다).
// 해와 달은 낮은 정밀도의 식이라 해는 0.02도, 달은 0.4도쯤 틀린다. 화면에서는 구별되지 않는다.
// 방향은 (동, 북, 위) 단위 벡터다. 공장 좌표나 언리얼 좌표로 돌리는 일은 부르는 쪽이 한다.
#pragma once

#include <cmath>

namespace Twin
{
struct FSkyDir
{
	double E = 0.0, N = 0.0, U = 0.0;

	double Altitude() const { return std::asin(U > 1.0 ? 1.0 : U < -1.0 ? -1.0 : U) * 57.29577951308232; }        // 도
	double Azimuth() const                                                                                         // 북에서 동으로 잰 도 (0~360)
	{
		const double A = std::atan2(E, N) * 57.29577951308232;
		return A < 0.0 ? A + 360.0 : A;
	}
	double Dot(const FSkyDir& O) const { return E * O.E + N * O.N + U * O.U; }
};

struct FSkyNow
{
	FSkyDir Sun, Moon;
	FSkyDir AxisX, AxisY, AxisZ;                           // 별자리표의 축: 적경 0시, 적경 6시, 하늘의 북극
	double MoonLit = 0.0;                                  // 달의 밝은 부분 (0 삭 ~ 1 망)
};

// 2000-01-01 12:00 UTC 부터의 날수. 달력 날짜 0시에서 시작해 Seconds 초가 지난 때이고, Zone 은 그 시계의 시간대 (한국 9)
inline double SkyDays(int Year, int Month, int Day, double Seconds, double Zone)
{
	const int A = (14 - Month) / 12, Y = Year + 4800 - A, M = Month + 12 * A - 3;
	const int Julian = Day + (153 * M + 2) / 5 + 365 * Y + Y / 4 - Y / 100 + Y / 400 - 32045;     // 그날 정오의 율리우스일
	return static_cast<double>(Julian - 2451545) - 0.5 + Seconds / 86400.0 - Zone / 24.0;
}

inline FSkyNow SkyAt(double Days, double Latitude, double Longitude)
{
	const double R = 0.017453292519943295;
	const auto Sin = [R](double Deg) { return std::sin(Deg * R); };
	const auto Cos = [R](double Deg) { return std::cos(Deg * R); };
	const double Tilt = 23.4393 - 3.563e-7 * Days;
	const double Sidereal = std::fmod(280.46061837 + 360.98564736629 * Days + Longitude, 360.0);

	// 적도 좌표의 단위 벡터를 지평 좌표로
	const auto Local = [&](double X, double Y, double Z)
	{
		const double Hx = X * Cos(Sidereal) + Y * Sin(Sidereal);          // 남쪽 자오선
		const double Hy = -X * Sin(Sidereal) + Y * Cos(Sidereal);         // 동쪽
		FSkyDir D;
		D.E = Hy;
		D.N = Z * Cos(Latitude) - Hx * Sin(Latitude);
		D.U = Z * Sin(Latitude) + Hx * Cos(Latitude);
		return D;
	};
	const auto Ecliptic = [&](double L, double B)
	{
		const double Y = Cos(B) * Sin(L), Z = Sin(B);
		return Local(Cos(B) * Cos(L), Cos(Tilt) * Y - Sin(Tilt) * Z, Sin(Tilt) * Y + Cos(Tilt) * Z);
	};

	const double G = 357.529 + 0.98560028 * Days;                          // 해의 평균 근점 이각
	const double SunL = 280.459 + 0.98564736 * Days + 1.915 * Sin(G) + 0.020 * Sin(2.0 * G);
	const double Mm = 134.963 + 13.064993 * Days, F = 93.272 + 13.229350 * Days, D = 297.850 + 12.190749 * Days;
	const double MoonL = 218.316 + 13.176396 * Days + 6.289 * Sin(Mm) + 1.274 * Sin(2.0 * D - Mm) + 0.658 * Sin(2.0 * D)
		+ 0.214 * Sin(2.0 * Mm) - 0.186 * Sin(G) - 0.114 * Sin(2.0 * F);
	const double MoonB = 5.128 * Sin(F) + 0.281 * Sin(Mm + F) + 0.278 * Sin(Mm - F);

	FSkyNow Now;
	Now.Sun = Ecliptic(SunL, 0.0);
	Now.Moon = Ecliptic(MoonL, MoonB);
	Now.AxisX = Local(1.0, 0.0, 0.0);
	Now.AxisY = Local(0.0, 1.0, 0.0);
	Now.AxisZ = Local(0.0, 0.0, 1.0);
	Now.MoonLit = 0.5 * (1.0 - Cos(MoonL - SunL) * Cos(MoonB));
	return Now;
}
}
