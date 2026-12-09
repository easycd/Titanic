// 공장 좌표계(오른손, Z-up, m, 도)의 4x4 변환.
#pragma once

#include <cmath>

namespace Twin
{
struct FVec3
{
	double X = 0.0, Y = 0.0, Z = 0.0;
};

struct FMat4
{
	double M[4][4];                                        // M[행][열], 열벡터 기준 (p' = M p)

	static FMat4 Identity()
	{
		FMat4 R;
		for (int I = 0; I < 4; ++I)
		{
			for (int J = 0; J < 4; ++J)
			{
				R.M[I][J] = (I == J) ? 1.0 : 0.0;
			}
		}
		return R;
	}
};

inline FMat4 operator*(const FMat4& A, const FMat4& B)
{
	FMat4 R;
	for (int I = 0; I < 4; ++I)
	{
		for (int J = 0; J < 4; ++J)
		{
			double S = 0.0;
			for (int K = 0; K < 4; ++K)
			{
				S += A.M[I][K] * B.M[K][J];
			}
			R.M[I][J] = S;
		}
	}
	return R;
}

inline double Radians(double Deg) { return Deg * 3.14159265358979323846 / 180.0; }

inline FMat4 Translation(double X, double Y, double Z)
{
	FMat4 R = FMat4::Identity();
	R.M[0][3] = X;
	R.M[1][3] = Y;
	R.M[2][3] = Z;
	return R;
}

// Axis: 0 = X, 1 = Y, 2 = Z
inline FMat4 Rotation(int Axis, double Deg)
{
	const double C = std::cos(Radians(Deg));
	const double S = std::sin(Radians(Deg));
	FMat4 R = FMat4::Identity();
	if (Axis == 0)
	{
		R.M[1][1] = C; R.M[1][2] = -S; R.M[2][1] = S; R.M[2][2] = C;
	}
	else if (Axis == 1)
	{
		R.M[0][0] = C; R.M[0][2] = S; R.M[2][0] = -S; R.M[2][2] = C;
	}
	else
	{
		R.M[0][0] = C; R.M[0][1] = -S; R.M[1][0] = S; R.M[1][1] = C;
	}
	return R;
}

// roll(x), pitch(y), yaw(z) 순서로 적용
inline FMat4 Rpy(double Roll, double Pitch, double Yaw)
{
	return Rotation(2, Yaw) * Rotation(1, Pitch) * Rotation(0, Roll);
}

inline FMat4 Pose(double X, double Y, double Z, double Yaw)
{
	FMat4 R = Rotation(2, Yaw);
	R.M[0][3] = X;
	R.M[1][3] = Y;
	R.M[2][3] = Z;
	return R;
}

// 회전과 이동만 있는 변환의 역
inline FMat4 RigidInverse(const FMat4& A)
{
	FMat4 R = FMat4::Identity();
	for (int I = 0; I < 3; ++I)
	{
		for (int J = 0; J < 3; ++J)
		{
			R.M[I][J] = A.M[J][I];
		}
	}
	for (int I = 0; I < 3; ++I)
	{
		R.M[I][3] = -(R.M[I][0] * A.M[0][3] + R.M[I][1] * A.M[1][3] + R.M[I][2] * A.M[2][3]);
	}
	return R;
}

// 임의 축 회전 (로드리게스)
inline FMat4 AxisAngle(double Ax, double Ay, double Az, double Deg)
{
	const double Len = std::sqrt(Ax * Ax + Ay * Ay + Az * Az);
	FMat4 R = FMat4::Identity();
	if (Len < 1e-12)
	{
		return R;
	}
	const double X = Ax / Len, Y = Ay / Len, Z = Az / Len;
	const double S = std::sin(Radians(Deg));
	const double C1 = 1.0 - std::cos(Radians(Deg));
	const double K[3][3] = {{0.0, -Z, Y}, {Z, 0.0, -X}, {-Y, X, 0.0}};
	for (int I = 0; I < 3; ++I)
	{
		for (int J = 0; J < 3; ++J)
		{
			double KK = 0.0;
			for (int N = 0; N < 3; ++N)
			{
				KK += K[I][N] * K[N][J];
			}
			R.M[I][J] = (I == J ? 1.0 : 0.0) + S * K[I][J] + C1 * KK;
		}
	}
	return R;
}
}
