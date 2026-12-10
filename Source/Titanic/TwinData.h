// 공장 데이터(Content/Data)를 읽고 공장 좌표를 언리얼 좌표로 바꾼다.
#pragma once

#include "CoreMinimal.h"
#include "TwinScene.h"

#include <string>

namespace TwinData
{
// Content/Data 아래의 글 파일 하나를 읽는다. 예: yard_ground.json, sim/production_plan.csv
TITANIC_API bool LoadText(const FString& Name, std::string& Out, FString& OutError);

// layout.json 과 assets.json 을 읽는다
TITANIC_API bool LoadScene(Twin::FScene& Scene, FString& OutError);

// 메시 이름으로 에셋 경로를 만든다. 예: /Game/Meshes/SM_gv90_body.SM_gv90_body
TITANIC_API FString MeshPackage(const FString& MeshName);
TITANIC_API FString MeshObjectPath(const FString& MeshName);

// 공장 좌표는 m, 오른손, +Y 북쪽. 언리얼은 cm, 왼손이라 Y 부호를 뒤집는다.
inline FVector ToPoint(double X, double Y, double Z)
{
	return FVector(X * 100.0, -Y * 100.0, Z * 100.0);
}

inline FTransform ToTransform(const Twin::FMat4& M, double ScaleZ = 1.0)
{
	const FVector AxisX(M.M[0][0], -M.M[1][0], M.M[2][0]);
	const FVector AxisY(-M.M[0][1], M.M[1][1], -M.M[2][1]);
	const FVector AxisZ(M.M[0][2], -M.M[1][2], M.M[2][2]);
	const FQuat Rotation(FMatrix(AxisX, AxisY, AxisZ, FVector::ZeroVector));
	return FTransform(Rotation.GetNormalized(), ToPoint(M.M[0][3], M.M[1][3], M.M[2][3]), FVector(1.0, 1.0, ScaleZ));
}
}
