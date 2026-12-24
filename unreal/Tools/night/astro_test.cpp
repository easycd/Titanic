// TwinAstro.h 확인. 엔진 없이 빌드한다:  python Tools/night/astro_test.py
#include "../../Source/Titanic/Core/TwinAstro.h"
#include <cstdio>

int main()
{
	const double Lat = 35.5469246, Lon = 129.3680021;
	int Bad = 0;
	const auto Check = [&Bad](const char* Name, double Got, double Want, double Tol)
	{
		const bool bOk = std::fabs(Got - Want) <= Tol;
		Bad += bOk ? 0 : 1;
		std::printf("%s %-34s %9.3f (기준 %.3f +- %.2f)\n", bOk ? "ok  " : "FAIL", Name, Got, Want, Tol);
	};
	Check("J2000", Twin::SkyDays(2000, 1, 1, 43200.0, 0.0), 0.0, 1e-9);
	Check("2026-09-24 00:00 KST", Twin::SkyDays(2026, 9, 24, 0.0, 9.0), 9762.125, 1e-9);
	const auto At = [&](double Hour) { return Twin::SkyAt(Twin::SkyDays(2026, 9, 24, Hour * 3600.0, 9.0), Lat, Lon); };
	// 해가 뜨고 지는 때 (위 가장자리, 굴절 포함 -0.833도)
	const auto Cross = [&](double A, double B)
	{
		const bool bUp = At(A).Sun.Altitude() > -0.833;
		for (int I = 0; I < 40; ++I)
		{
			const double M = (A + B) * 0.5;
			((At(M).Sun.Altitude() > -0.833) == bUp ? A : B) = M;
		}
		return A;
	};
	Check("해뜸 (시)", Cross(3.0, 12.0), 6.0 + 12.0 / 60.0, 0.05);
	Check("해짐 (시)", Cross(12.0, 21.0), 18.0 + 18.0 / 60.0, 0.05);
	Check("13시 해 고도", At(13.0).Sun.Altitude(), 52.2, 1.0);
	Check("13시 해 방위", At(13.0).Sun.Azimuth(), 199.0, 1.5);
	Check("북극성 쪽 고도 = 위도", At(5.0).AxisZ.Altitude(), Lat, 1e-6);
	Check("북극성 쪽 방위", At(5.0).AxisZ.N, std::cos(Lat * 0.0174532925), 1e-6);
	const Twin::FSkyNow Night = At(23.0);
	Check("23시 달 고도 (떠 있다)", Night.Moon.Altitude(), 40.0, 20.0);
	Check("23시 달의 밝은 부분", Night.MoonLit, 0.95, 0.05);
	Check("축의 직각", Night.AxisX.Dot(Night.AxisY), 0.0, 1e-9);
	// 축은 오른손 좌표계 (E, N, U)
	const Twin::FSkyDir &X = Night.AxisX, &Y = Night.AxisY, &Z = Night.AxisZ;
	Check("축의 오른손 방향", (X.E * Y.N - X.N * Y.E) * Z.U + (X.N * Y.U - X.U * Y.N) * Z.E + (X.U * Y.E - X.E * Y.U) * Z.N, 1.0, 1e-9);
	for (double H = 0.0; H < 24.0; H += 3.0)
	{
		const Twin::FSkyNow S = At(H);
		std::printf("  %02.0f시 해 %6.1f/%5.1f  달 %6.1f/%5.1f\n", H, S.Sun.Azimuth(), S.Sun.Altitude(), S.Moon.Azimuth(), S.Moon.Altitude());
	}
	std::printf(Bad ? "실패 %d\n" : "통과\n", Bad);
	return Bad;
}
