#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpectatorPawn.h"
#include "TwinPawn.generated.h"

// 화면 버튼과 숫자 키로 바로 가는 곳
UENUM(BlueprintType)
enum class ETwinPlace : uint8
{
	Factory,                                               // 공장 내부
	LineOff,                                               // 완성차 출구
	Yard,                                                  // 야적장 입구 인계 구역
	Pier,                                                  // 선적부두
};

// 공장 안팎을 날아다니며 둘러보는 카메라.
// WASD 이동, Space 상승, C 하강, Shift 를 누르는 동안 세 배로, 마우스 버튼을 누른 채 끌면 시점, 휠과 [ ] 로 카메라 속도, 1~4 로 장소 이동, G 디지털 보기, P 일시정지, - = 배속,
// Tab 패널 숨기기, M 2D 지도. AMR 을 누르면 그 AMR 의 카드, Esc 로 닫는다.
// VIN 이 있는 차를 누르면 그 차 뒤에 붙어 따라간다. 끌어서 둘러보고 휠로 거리를 바꾼다. 다른 곳을 누르면 풀린다.
UCLASS()
class TITANIC_API ATwinPawn : public ASpectatorPawn
{
	GENERATED_BODY()

public:
	ATwinPawn();

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void MoveForward(float Val) override;          // 글을 적거나 시각을 옮기며 계산하는 동안에는 움직이지 않는다
	virtual void MoveRight(float Val) override;
	virtual void MoveUp_World(float Val) override;         // 엔진 기본 키: Space·E 상승, C·Q·왼쪽 Ctrl 하강

	// 따라가는 차. 없으면 IsFollowing 이 false
	bool IsFollowing() const { return bFollowing; }
	int64 GetFollowSequence() const { return FollowSequence; }
	void Follow(int64 Sequence);
	void StopFollowing() { bFollowing = false; }

	// 화면의 그 자리 (픽셀) 에 보이는 VIN 차량. 벽이나 다른 물체에 가린 차는 고르지 않는다.
	bool PickAt(const FVector2D& Screen, int64& OutSequence) const;
	// 그 자리의 AMR 이름. 없으면 빈 글
	FString PickAmrAt(const FVector2D& Screen) const;

	UFUNCTION(BlueprintCallable, Category = "Twin")
	void GoToPlace(ETwinPlace Place);

	// 마지막으로 간 장소 (ETwinPlace 번호). 그 뒤로 카메라를 움직였어도 그대로 둔다. 간 적이 없으면 INDEX_NONE
	int32 GetLastPlace() const { return LastPlace; }

	// 공장 좌표 (m) 의 그 자리를 남쪽 위에서 내려다본다
	void LookAtGround(double X, double Y, double Z, double Distance = 60.0);
	void LookFrom(double EyeX, double EyeY, double EyeZ, double X, double Y, double Z);

	// 카메라가 나는 속도 (m/s). 2 에서 400 사이로 맞춘다. Shift 로 빨라진 몫은 넣지 않은 값이다.
	UFUNCTION(BlueprintCallable, Category = "Twin")
	void SetCameraSpeed(float MetersPerSecond);

	UFUNCTION(BlueprintPure, Category = "Twin")
	float GetCameraSpeed() const;

	// 화면의 그 자리 (px) 를 누른 것과 같다: AMR 이면 카드, 차면 따라가기, 빈 곳이면 그만두기
	void ClickAt(const FVector2D& Screen);

private:
	void PressMouse();
	void ReleaseMouse();
	void ToggleDigital();
	void TogglePause();
	void Faster();
	void Slower();
	void SpeedUp();
	void SpeedDown();
	void GoFactory() { GoToPlace(ETwinPlace::Factory); }
	void GoLineOff() { GoToPlace(ETwinPlace::LineOff); }
	void GoYard() { GoToPlace(ETwinPlace::Yard); }
	void GoPier() { GoToPlace(ETwinPlace::Pier); }
	void TogglePanels();
	void ToggleMap();
	void CloseAmrCard();
	bool CanMove() const;                                  // 3D 가 보이는 화면인가. 아니면 휠과 속도 키를 쓰지 않는다
	bool CanLift() const;                                  // 상승, 하강, Shift 를 받는가. 3D 가 보이고 글을 적는 중이 아닐 때
	bool IsTyping() const;                                 // 글 칸에 적는 중 (VIN 검색). 글 칸이 받지 않은 키는 화면까지 올라온다
	bool IsWorking() const;                                // 시각을 옮기며 계산하는 중
	void ApplySpeed();
	class STwinDashboard* Dashboard() const;

	float BaseSpeed = 25.0f;                               // 휠과 [ ] 로 맞춘 속도 (m/s)
	bool bBoost = false;                                   // Shift 를 누르고 있다

	bool bFollowing = false;
	int64 FollowSequence = 0;
	double FollowYaw = 0.0;                                // 지난 프레임에 차가 향하던 쪽
	float FollowDistance = 1100.0f;                        // 차에서 카메라까지 (cm)
	double PressTime = 0.0;
	FVector2D PressAt = FVector2D::ZeroVector;
	FRotator PressView = FRotator::ZeroRotator;
	bool bPressValid = false;
	int32 LastPlace = INDEX_NONE;
};
