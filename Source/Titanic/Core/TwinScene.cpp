#include "TwinScene.h"

#include <algorithm>
#include <cmath>

namespace Twin
{
namespace
{
int Count(const JValue& V)
{
	return static_cast<int>(V.Size());
}

FVec3 ReadVec3(const JValue& V)
{
	FVec3 R;
	R.X = V[static_cast<size_t>(0)].AsNum();
	R.Y = V[static_cast<size_t>(1)].AsNum();
	R.Z = V[static_cast<size_t>(2)].AsNum();
	return R;
}

FMat4 ReadPosRpy(const JValue& Pos, const JValue& RpyDeg)
{
	const FVec3 P = ReadVec3(Pos);
	const FVec3 R = ReadVec3(RpyDeg);
	return Translation(P.X, P.Y, P.Z) * Rpy(R.X, R.Y, R.Z);
}

// 3x4 행렬 (행 우선 12개)
FMat4 ReadM34(const JValue& V)
{
	FMat4 R = FMat4::Identity();
	for (int I = 0; I < 3; ++I)
	{
		for (int J = 0; J < 4; ++J)
		{
			R.M[I][J] = V[static_cast<size_t>(I * 4 + J)].AsNum();
		}
	}
	return R;
}

void ReadKeys(const JValue& V, int Stride, std::vector<double>& Out)
{
	Out.clear();
	Out.reserve(V.Size() * static_cast<size_t>(Stride));
	for (const JValue& Key : V.Arr)
	{
		for (int I = 0; I < Stride; ++I)
		{
			Out.push_back(Key[static_cast<size_t>(I)].AsNum());
		}
	}
}

bool Between(double Tau, double A, double B)
{
	return A <= B ? (A <= Tau && Tau < B) : (Tau >= A || Tau < B);
}

const double WalkBackSpeed = 1.2;                          // 작업자가 공정 시작점으로 돌아가는 속도 (m/s)
}

double PosMod(double A, double B)
{
	const double R = std::fmod(A, B);
	return R < 0.0 ? R + B : R;
}

void SampleKeys(const std::vector<double>& Keys, int Stride, double T, double* Out)
{
	const int N = static_cast<int>(Keys.size()) / Stride;
	const double* K = Keys.data();
	if (N == 0)
	{
		for (int I = 0; I < Stride - 1; ++I)
		{
			Out[I] = 0.0;
		}
		return;
	}
	const double* Pick = nullptr;
	if (T <= K[0])
	{
		Pick = K;
	}
	else if (T >= K[(N - 1) * Stride])
	{
		Pick = K + (N - 1) * Stride;
	}
	if (Pick)
	{
		for (int I = 0; I < Stride - 1; ++I)
		{
			Out[I] = Pick[I + 1];
		}
		return;
	}
	int Lo = 0, Hi = N - 1;
	while (Hi - Lo > 1)
	{
		const int Mid = (Lo + Hi) / 2;
		if (K[Mid * Stride] <= T)
		{
			Lo = Mid;
		}
		else
		{
			Hi = Mid;
		}
	}
	const double* A = K + Lo * Stride;
	const double* B = K + Hi * Stride;
	const double F = (T - A[0]) / std::max(B[0] - A[0], 1e-9);
	for (int I = 0; I < Stride - 1; ++I)
	{
		Out[I] = A[I + 1] + (B[I + 1] - A[I + 1]) * F;
	}
}

void PartWorlds(const FAssetDef& Asset, const FMat4& Root, const FVec3* Move, const double* Joints,
	std::vector<FMat4>& Out)
{
	const int N = static_cast<int>(Asset.Parts.size());
	Out.resize(static_cast<size_t>(N));
	for (int I = 0; I < N; ++I)
	{
		const FPartDef& P = Asset.Parts[static_cast<size_t>(I)];
		FMat4 M = P.Local;
		if (Move)
		{
			M = M * Translation(Move[I].X, Move[I].Y, Move[I].Z);
		}
		if (Joints && P.bRevolute && Joints[I] != 0.0)
		{
			M = M * AxisAngle(P.Axis.X, P.Axis.Y, P.Axis.Z, Joints[I]);
		}
		Out[static_cast<size_t>(I)] = (P.Parent >= 0 ? Out[static_cast<size_t>(P.Parent)] : Root) * M;
	}
}

int FAssetDef::FindPart(const std::string& PartName) const
{
	for (size_t I = 0; I < Parts.size(); ++I)
	{
		if (Parts[I].Name == PartName)
		{
			return static_cast<int>(I);
		}
	}
	return -1;
}

int FAssetDef::BodyPart() const
{
	const int I = FindPart("body");
	return I >= 0 ? I : 0;
}

int FScene::FindAsset(const std::string& AssetName) const
{
	for (size_t I = 0; I < AssetDefs.size(); ++I)
	{
		if (AssetDefs[I].Name == AssetName)
		{
			return static_cast<int>(I);
		}
	}
	return -1;
}

bool FScene::LoadAssets(const JValue& Root, std::string& Error)
{
	AssetDefs.clear();
	AssetDefs.reserve(Root.Obj.size());
	for (const std::pair<std::string, JValue>& KV : Root.Obj)
	{
		const JValue& JA = KV.second;
		FAssetDef A;
		A.Name = KV.first;
		A.Kind = JA["kind"].AsStr();

		// 부모가 먼저 오도록 순서를 잡는다
		const JValue& JParts = JA["parts"];
		std::vector<int> Order;
		std::vector<bool> Done(JParts.Size(), false);
		while (Order.size() < JParts.Size())
		{
			const size_t Before = Order.size();
			for (int I = 0; I < Count(JParts); ++I)
			{
				if (Done[static_cast<size_t>(I)])
				{
					continue;
				}
				const JValue& Parent = JParts[static_cast<size_t>(I)]["parent"];
				bool bReady = Parent.IsNull();
				for (const int J : Order)
				{
					bReady = bReady || JParts[static_cast<size_t>(J)]["name"].AsStr() == Parent.AsStr();
				}
				if (bReady)
				{
					Done[static_cast<size_t>(I)] = true;
					Order.push_back(I);
				}
			}
			if (Order.size() == Before)
			{
				Error = "asset " + A.Name + ": part parent not found";
				return false;
			}
		}
		for (const int I : Order)
		{
			const JValue& JP = JParts[static_cast<size_t>(I)];
			FPartDef P;
			P.Name = JP["name"].AsStr();
			P.Mesh = JP["mesh"].AsStr();
			P.Parent = JP["parent"].IsNull() ? -1 : A.FindPart(JP["parent"].AsStr());
			P.Local = ReadPosRpy(JP["pos"], JP["rpy"]);
			const JValue& Joint = JP["joint"];
			if (Joint.IsObject())
			{
				P.bRevolute = Joint["type"].AsStr() == "revolute";
				P.Axis = ReadVec3(Joint["axis"]);
			}
			for (const JValue& JH : JP["hulls"].Arr)
			{
				FHull H;
				H.Points.reserve(JH.Size());
				for (const JValue& JPt : JH.Arr)
				{
					H.Points.push_back(ReadVec3(JPt));
				}
				P.Hulls.push_back(std::move(H));
			}
			A.Parts.push_back(std::move(P));
		}
		const JValue& Meta = JA["meta"];
		for (const JValue& JC : Meta["channels"].Arr)
		{
			FChannel C;
			C.Part = A.FindPart(JC["part"].AsStr());
			if (C.Part < 0)
			{
				Error = "asset " + A.Name + ": channel part not found";
				return false;
			}
			const std::string& Mode = JC["mode"].AsStr();
			C.Mode = Mode == "move_y" ? FChannel::MoveY : (Mode == "scale_z" ? FChannel::ScaleZ : FChannel::MoveZ);
			C.bLift = JC["src"].AsStr() == "lift";
			C.K = JC["k"].AsNum();
			C.B = JC["b"].AsNum();
			C.bRelWorld = JC["rel"].AsStr() == "world";
			C.bRelGap = JC["rel"].AsStr() == "gap";
			A.Channels.push_back(C);
		}
		for (const std::pair<std::string, JValue>& JS : Meta["slots"].Obj)
		{
			FNamedOffset S;
			S.Name = JS.first;
			S.Offset = ReadVec3(JS.second);
			A.Slots.push_back(S);
		}
		A.PayloadPart = Meta.Has("payload_part") ? std::max(A.FindPart(Meta["payload_part"].AsStr()), 0) : 0;
		A.PayloadZ = Meta["payload_z"].AsNum();
		for (const std::pair<std::string, JValue>& JPose : Meta["poses"].Obj)
		{
			FPoseDef Pose;
			Pose.Name = JPose.first;
			for (const std::pair<std::string, JValue>& JJ : JPose.second.Obj)
			{
				FJointValue V;
				V.Part = A.FindPart(JJ.first);
				V.Deg = JJ.second.AsNum();
				if (V.Part >= 0)
				{
					Pose.Joints.push_back(V);
				}
			}
			A.Poses.push_back(std::move(Pose));
		}
		const JValue& Walk = Meta["walk"];
		A.WalkThigh = Walk["thigh"].AsNum();
		A.WalkShin = Walk["shin"].AsNum();
		A.WalkUpperArm = Walk["upper_arm"].AsNum();
		A.WalkForearm = Walk["forearm"].AsNum();
		A.WalkStride = Walk["stride"].AsNum(1.0);
		AssetDefs.push_back(std::move(A));
	}

	// 다른 에셋을 가리키는 항목은 전부 읽은 뒤에 잇는다
	for (size_t I = 0; I < AssetDefs.size(); ++I)
	{
		const JValue& Meta = Root.Obj[I].second["meta"];
		for (const JValue& JAt : Meta["attach"].Arr)
		{
			FAttachDef At;
			At.Asset = FindAsset(JAt["asset"].AsStr());
			At.Local = ReadPosRpy(JAt["pos"], JAt["rpy"]);
			if (At.Asset < 0)
			{
				Error = "asset " + AssetDefs[I].Name + ": attach asset not found";
				return false;
			}
			AssetDefs[I].Attach.push_back(At);
		}
		for (const JValue& JC : Meta["components"].Arr)
		{
			FComponentDef C;
			C.Name = JC["name"].AsStr();
			C.Asset = FindAsset(JC["asset"].AsStr());
			C.Local = ReadPosRpy(JC["pos"], JC["rpy"]);
			if (C.Asset < 0)
			{
				Error = "asset " + AssetDefs[I].Name + ": component asset not found";
				return false;
			}
			AssetDefs[I].Components.push_back(C);
		}
	}
	return true;
}

int FScene::AddGroup(const std::string& GroupName, EGroupKind Kind, bool bStatic)
{
	FGroup G;
	G.Name = GroupName;
	G.Kind = Kind;
	G.bStatic = bStatic;
	G.FirstSlot = static_cast<int>(SlotDefs.size());
	GroupDefs.push_back(G);
	return static_cast<int>(GroupDefs.size()) - 1;
}

void FScene::AddSlot(int Asset, int Part, const std::string& Label)
{
	FSlot S;
	S.Group = static_cast<int>(GroupDefs.size()) - 1;
	S.Asset = Asset;
	S.Part = Part;
	S.Label = Label;
	SlotDefs.push_back(S);
}

void FScene::AddAssetSlots(int Asset, const std::string& Prefix)
{
	const FAssetDef& A = AssetDefs[static_cast<size_t>(Asset)];
	for (int P = 0; P < static_cast<int>(A.Parts.size()); ++P)
	{
		AddSlot(Asset, P, Prefix + A.Parts[static_cast<size_t>(P)].Name);
	}
}

void FScene::CloseGroup()
{
	FGroup& G = GroupDefs.back();
	G.NumSlots = static_cast<int>(SlotDefs.size()) - G.FirstSlot;
}

bool FScene::Load(const std::string& LayoutText, const std::string& AssetsText, std::string& Error)
{
	JValue AssetsJson;
	if (!ParseJson(AssetsText, AssetsJson, Error) || !ParseJson(LayoutText, LayoutJson, Error))
	{
		return false;
	}
	if (!LoadAssets(AssetsJson, Error))
	{
		return false;
	}
	GroupDefs.clear();
	SlotDefs.clear();
	ExitDefs.clear();
	Tracks.clear();
	Robots.clear();
	Workers.clear();
	VehicleBom.clear();

	const JValue& L = LayoutJson;
	TaktSec = L["meta"]["takt"].AsNum(120.0);
	RateScale = std::max(L["meta"]["rate"].AsNum(1.0), 0.01);
	BuildingX = L["building"]["size"][static_cast<size_t>(0)].AsNum();
	BuildingY = L["building"]["size"][static_cast<size_t>(1)].AsNum();
	for (const JValue& JE : L["exits"].Arr)
	{
		FExit E;
		E.Id = JE["id"].AsStr();
		E.X = JE["x"].AsNum();
		E.Y = JE["y"].AsNum();
		E.Wall = JE["wall"].AsStr().empty() ? 'W' : JE["wall"].AsStr()[0];
		ExitDefs.push_back(E);
	}

	// 고정물: 설비와 건물
	std::vector<FMat4> PropRoots;
	for (const JValue& JP : L["props"].Arr)
	{
		const int Asset = FindAsset(JP["asset"].AsStr());
		if (Asset < 0)
		{
			continue;
		}
		AddGroup("prop:" + JP["id"].AsStr(), EGroupKind::Prop, true);
		AddAssetSlots(Asset, "");
		CloseGroup();
		PropRoots.push_back(Pose(JP["x"].AsNum(), JP["y"].AsNum(), JP["z"].AsNum(), JP["yaw"].AsNum()));
	}
	for (const JValue& JB : L["baked"].Arr)
	{
		const int Asset = FindAsset(JB.AsStr());
		if (Asset < 0)
		{
			continue;
		}
		AddGroup("site:" + JB.AsStr(), EGroupKind::Site, true);
		AddAssetSlots(Asset, "");
		CloseGroup();
		PropRoots.push_back(FMat4::Identity());
	}
	const int NumStaticGroups = static_cast<int>(GroupDefs.size());

	// 차량과 캐리어
	for (const std::pair<std::string, JValue>& KV : L["tracks"].Obj)
	{
		const JValue& JT = KV.second;
		FTrack Tr;
		Tr.Id = KV.first;
		Tr.Asset = FindAsset(JT["carrier"].AsStr());
		Tr.Count = JT["count"].AsInt();
		Tr.Period = JT["period"].AsNum();
		Tr.TStart = JT["t_start"].AsNum();
		ReadKeys(JT["keys"], 7, Tr.Keys);
		if (Tr.Asset < 0 || Tr.Keys.empty() || Tr.Period <= 0.0)
		{
			Error = "track " + Tr.Id + ": bad carrier or keys";
			return false;
		}
		const FAssetDef& A = AssetDefs[static_cast<size_t>(Tr.Asset)];
		Tr.FirstGroup = static_cast<int>(GroupDefs.size());
		if (Tr.Id == "vehicle")
		{
			for (const FComponentDef& C : A.Components)
			{
				std::vector<FSpan> Spans;
				for (const JValue& JS : JT["bom"][C.Name.c_str()].Arr)
				{
					FSpan S;
					S.A = JS[static_cast<size_t>(0)].AsNum();
					S.B = JS[static_cast<size_t>(1)].AsNum();
					Spans.push_back(S);
				}
				VehicleBom.push_back(std::move(Spans));
			}
			for (int I = 0; I < Tr.Count; ++I)
			{
				AddGroup("vehicle#" + std::to_string(I), EGroupKind::Vehicle, false);
				for (const FComponentDef& C : A.Components)
				{
					AddSlot(C.Asset, AssetDefs[static_cast<size_t>(C.Asset)].BodyPart(), C.Name);
				}
				CloseGroup();
			}
			Tr.SlotsPerUnit = static_cast<int>(A.Components.size());
			Vehicle = std::move(Tr);
			continue;
		}
		for (int I = 0; I < Tr.Count; ++I)
		{
			AddGroup(Tr.Id + "#" + std::to_string(I), EGroupKind::Carrier, false);
			AddAssetSlots(Tr.Asset, "");
			for (const FAttachDef& At : A.Attach)
			{
				AddSlot(At.Asset, AssetDefs[static_cast<size_t>(At.Asset)].BodyPart(),
					AssetDefs[static_cast<size_t>(At.Asset)].Name);
			}
			int Slot = static_cast<int>(A.Parts.size() + A.Attach.size());
			for (const JValue& JPl : JT["payload"].Arr)
			{
				const int PlAsset = FindAsset(JPl["asset"].AsStr());
				if (PlAsset < 0)
				{
					Error = "track " + Tr.Id + ": payload asset not found";
					return false;
				}
				AddSlot(PlAsset, AssetDefs[static_cast<size_t>(PlAsset)].BodyPart(), "payload_" + JPl["slot"].AsStr());
				if (I == 0)
				{
					FTrackPayload Pl;
					Pl.Slot = Slot;
					Pl.TOn = JPl["t_on"].AsNum();
					Pl.TOff = JPl["t_off"].AsNum();
					Pl.BasePart = A.PayloadPart;
					Pl.Local = Translation(0.0, 0.0, A.PayloadZ);
					for (const FNamedOffset& S : A.Slots)
					{
						if (S.Name == JPl["slot"].AsStr())
						{
							Pl.BasePart = std::max(A.FindPart("frame"), 0);
							Pl.Local = Translation(S.Offset.X, S.Offset.Y, S.Offset.Z);
						}
					}
					Tr.Payload.push_back(Pl);
				}
				++Slot;
			}
			CloseGroup();
		}
		Tr.SlotsPerUnit = static_cast<int>(A.Parts.size() + A.Attach.size() + Tr.Payload.size());
		Tracks.push_back(std::move(Tr));
	}

	// 로봇
	for (const JValue& JR : L["robots"].Arr)
	{
		FRobot R;
		R.Id = JR["id"].AsStr();
		R.Asset = FindAsset("robot_" + JR["model"].AsStr());
		const int Tool = FindAsset("tool_" + JR["tool"].AsStr());
		if (R.Asset < 0 || Tool < 0)
		{
			Error = "robot " + R.Id + ": model or tool asset not found";
			return false;
		}
		const FAssetDef& A = AssetDefs[static_cast<size_t>(R.Asset)];
		R.X = JR["x"].AsNum();
		R.Y = JR["y"].AsNum();
		R.Z = JR["z"].AsNum();
		R.Yaw = JR["yaw"].AsNum();
		R.TIn = JR["t_in"].AsNum();
		R.bGantry = JR["mount"].AsStr() == "gantry";
		const JValue& JTr = JR["track"];
		if (JTr.IsObject())
		{
			R.bTrack = true;
			R.TrDir = JTr["dir"].AsNum();
			R.TrLength = JTr["length"].AsNum();
			R.TrTIn = JTr["t_in"].AsNum();
			R.TrStart = JTr["t_start"].AsNum();
			R.TrTrack = JTr["t_track"].AsNum(1.0);
			R.TrReturn = JTr["t_return"].AsNum(1.0);
			R.TrPeriod = JTr["period"].AsNum(TaktSec);
		}
		R.Period = JR["program"]["period"].AsNum(TaktSec);
		ReadKeys(JR["program"]["keys"], 7, R.Keys);
		for (int K = 0; K < 6; ++K)
		{
			R.Joint[K] = A.FindPart("j" + std::to_string(K + 1));
			if (R.Joint[K] < 0)
			{
				Error = "robot " + R.Id + ": joint part not found";
				return false;
			}
		}
		R.Group = AddGroup("robot:" + R.Id, EGroupKind::Robot, false);
		AddAssetSlots(R.Asset, "");
		AddSlot(Tool, AssetDefs[static_cast<size_t>(Tool)].BodyPart(), "tool");
		for (const JValue& JE : JR["extras"].Arr)
		{
			const int Extra = FindAsset(JE["asset"].AsStr());
			if (Extra < 0)
			{
				Error = "robot " + R.Id + ": extra asset not found";
				return false;
			}
			AddSlot(Extra, AssetDefs[static_cast<size_t>(Extra)].BodyPart(), AssetDefs[static_cast<size_t>(Extra)].Name);
			R.ExtraZ.push_back(JE["z"].AsNum());
		}
		for (const JValue& JPl : JR["payload"].Arr)
		{
			FRobotPayload Pl;
			Pl.Asset = FindAsset(JPl["asset"].AsStr());
			if (Pl.Asset < 0)
			{
				Error = "robot " + R.Id + ": payload asset not found";
				return false;
			}
			Pl.Grip = ReadM34(JPl["grip"]);
			Pl.TOn = JPl["t_on"].AsNum();
			Pl.TOff = JPl["t_off"].AsNum();
			Pl.bStage = JPl["stage"].IsArray();
			if (Pl.bStage)
			{
				Pl.Stage = ReadM34(JPl["stage"]);
				Pl.StageFrom = JPl["stage_from"].AsNum();
			}
			Pl.HeldSlot = static_cast<int>(SlotDefs.size());
			AddSlot(Pl.Asset, AssetDefs[static_cast<size_t>(Pl.Asset)].BodyPart(), "held_" + std::to_string(R.Payload.size()));
			R.Payload.push_back(Pl);
		}
		CloseGroup();
		bool bAnyStage = false;
		for (const FRobotPayload& Pl : R.Payload)
		{
			bAnyStage = bAnyStage || Pl.bStage;
		}
		if (bAnyStage)
		{
			R.StagedGroup = AddGroup("staged:" + R.Id, EGroupKind::Staged, false);
			for (FRobotPayload& Pl : R.Payload)
			{
				if (Pl.bStage)
				{
					Pl.StagedSlot = static_cast<int>(SlotDefs.size());
					AddSlot(Pl.Asset, AssetDefs[static_cast<size_t>(Pl.Asset)].BodyPart(), AssetDefs[static_cast<size_t>(Pl.Asset)].Name);
				}
			}
			CloseGroup();
		}
		Robots.push_back(std::move(R));
	}

	// 작업자
	WorkerAsset = FindAsset("worker");
	if (WorkerAsset >= 0)
	{
		const FAssetDef& A = AssetDefs[static_cast<size_t>(WorkerAsset)];
		const char* GaitNames[8] = {"thigh_l", "thigh_r", "shin_l", "shin_r", "upper_arm_l", "upper_arm_r", "forearm_l", "forearm_r"};
		for (int I = 0; I < 8; ++I)
		{
			Gait[I] = A.FindPart(GaitNames[I]);
		}
		const auto FindPose = [&A](const std::string& PoseName)
		{
			for (size_t I = 0; I < A.Poses.size(); ++I)
			{
				if (A.Poses[I].Name == PoseName)
				{
					return static_cast<int>(I);
				}
			}
			return -1;
		};
		WorkPose = FindPose("work");
		IdlePose = FindPose("stand");
		const char* MotionNames[6] = {"torso", "head", "upper_arm_l", "upper_arm_r", "forearm_l", "forearm_r"};
		for (int I = 0; I < 6; ++I)
		{
			Motion[I] = A.FindPart(MotionNames[I]);
		}
		for (const JValue& JW : L["workers"].Arr)
		{
			FWorker W;
			W.Id = JW["id"].AsStr();
			W.X = JW["x"].AsNum();
			W.Y = JW["y"].AsNum();
			W.Yaw = JW["yaw"].AsNum();
			W.Pose = FindPose(JW["pose"].AsStr());
			const JValue& JWalk = JW["walk"];
			if (JWalk.IsObject())
			{
				W.bWalk = true;
				W.Dir = JWalk["dir"].AsNum();
				W.Speed = JWalk["speed"].AsNum();
				W.TIn = JWalk["t_in"].AsNum();
				W.TStart = JWalk["t_start"].AsNum();
				W.TWork = JWalk["t_work"].AsNum(1.0);
				W.Period = JWalk["period"].AsNum(TaktSec);
			}
			W.Group = AddGroup("worker:" + W.Id, EGroupKind::Worker, false);
			AddAssetSlots(WorkerAsset, "");
			CloseGroup();
			Workers.push_back(std::move(W));
		}
	}

	// 고정물은 한 번만 계산해 둔다
	StaticStates.assign(SlotDefs.size(), FSlotState());
	StaticRoots.assign(GroupDefs.size(), FMat4::Identity());
	std::vector<FMat4> W;
	for (int G = 0; G < NumStaticGroups; ++G)
	{
		const FGroup& Group = GroupDefs[static_cast<size_t>(G)];
		const FMat4& Root = PropRoots[static_cast<size_t>(G)];
		StaticRoots[static_cast<size_t>(G)] = Root;
		if (Group.NumSlots == 0)
		{
			continue;
		}
		const FAssetDef& A = AssetDefs[static_cast<size_t>(SlotDefs[static_cast<size_t>(Group.FirstSlot)].Asset)];
		PartWorlds(A, Root, nullptr, nullptr, W);
		for (int S = 0; S < Group.NumSlots; ++S)
		{
			FSlotState& State = StaticStates[static_cast<size_t>(Group.FirstSlot + S)];
			State.bVisible = true;
			State.World = W[static_cast<size_t>(S)];
		}
	}
	return true;
}

void FScene::Evaluate(double T, FFrame& Out, bool bStatics, const IWorkerOverride* Override) const
{
	if (Out.Slots.size() != SlotDefs.size() || Out.Roots.size() != GroupDefs.size())
	{
		Out.Slots = StaticStates;
		Out.Roots = StaticRoots;
	}
	else if (bStatics)
	{
		for (size_t G = 0; G < GroupDefs.size(); ++G)
		{
			const FGroup& Group = GroupDefs[G];
			if (!Group.bStatic)
			{
				continue;
			}
			Out.Roots[G] = StaticRoots[G];
			for (int S = Group.FirstSlot; S < Group.FirstSlot + Group.NumSlots; ++S)
			{
				Out.Slots[static_cast<size_t>(S)] = StaticStates[static_cast<size_t>(S)];
			}
		}
	}
	EvalVehicles(T, Out);
	EvalTracks(T, Out);
	EvalRobots(T, Out);
	EvalWorkers(T, Out, Override);
}

bool FScene::VehicleTimes(long long Sequence, double& LineIn, double& LineOff) const
{
	if (Vehicle.Asset < 0 || Vehicle.Count <= 0 || Vehicle.Keys.size() < 7)
	{
		return false;
	}
	// 묶음 I 의 N 번째 바퀴가 순번 N * Count + I 다. 주기가 Count * 택트라서 순번이 하나 늘 때마다 택트 하나씩 늦다.
	long long Lap = Sequence / Vehicle.Count;
	if (Sequence % Vehicle.Count < 0)
	{
		--Lap;
	}
	const long long Unit = Sequence - Lap * Vehicle.Count;
	LineIn = Vehicle.TStart + static_cast<double>(Unit) * TaktSec + static_cast<double>(Lap) * Vehicle.Period;
	LineOff = LineIn + Vehicle.Keys[Vehicle.Keys.size() - 7] - Vehicle.TStart;
	return true;
}

long long FScene::VehicleSequence(int Unit, double T) const
{
	if (Vehicle.Count <= 0 || Vehicle.Period <= 0.0)
	{
		return 0;
	}
	const double Lap = std::floor((T - Unit * TaktSec - Vehicle.TStart) / Vehicle.Period);
	return static_cast<long long>(Lap) * Vehicle.Count + Unit;
}

bool FScene::VehicleOnLine(int Unit, double T) const
{
	if (Vehicle.Keys.size() < 7)
	{
		return false;
	}
	const double Tau = Vehicle.TStart + PosMod(T - Unit * TaktSec - Vehicle.TStart, Vehicle.Period);
	return Tau <= Vehicle.Keys[Vehicle.Keys.size() - 7];
}

void FScene::VehicleEnds(double In[2], double Off[2]) const
{
	In[0] = In[1] = Off[0] = Off[1] = 0.0;
	if (Vehicle.Keys.size() >= 7)
	{
		In[0] = Vehicle.Keys[1];
		In[1] = Vehicle.Keys[2];
		Off[0] = Vehicle.Keys[Vehicle.Keys.size() - 6];
		Off[1] = Vehicle.Keys[Vehicle.Keys.size() - 5];
	}
}

void FScene::EvalVehicles(double T, FFrame& Out) const
{
	if (Vehicle.Asset < 0)
	{
		return;
	}
	const FAssetDef& Car = AssetDefs[static_cast<size_t>(Vehicle.Asset)];
	const double TEnd = Vehicle.Keys[Vehicle.Keys.size() - 7];
	for (int I = 0; I < Vehicle.Count; ++I)
	{
		const int G = Vehicle.FirstGroup + I;
		const double Tau = Vehicle.TStart + PosMod(T - I * TaktSec - Vehicle.TStart, Vehicle.Period);
		double S[6];
		SampleKeys(Vehicle.Keys, 7, Tau, S);
		const FMat4 Root = Pose(S[0], S[1], S[2], S[3]);
		Out.Roots[static_cast<size_t>(G)] = Root;
		const int First = GroupDefs[static_cast<size_t>(G)].FirstSlot;
		for (size_t C = 0; C < Car.Components.size(); ++C)
		{
			FSlotState& State = Out.Slots[static_cast<size_t>(First) + C];
			bool bOn = false;
			if (Tau <= TEnd)                               // 출고 뒤에는 다음 투입까지 숨긴다
			{
				for (const FSpan& Span : VehicleBom[C])
				{
					bOn = bOn || (Span.A <= Tau && Tau < Span.B);
				}
			}
			State.bVisible = bOn;
			State.World = Root * Car.Components[C].Local;
			State.ScaleZ = 1.0;
		}
	}
}

void FScene::EvalTracks(double T, FFrame& Out) const
{
	std::vector<FMat4> W;
	std::vector<FVec3> Move;
	std::vector<double> Scale;
	for (const FTrack& Tr : Tracks)
	{
		const FAssetDef& A = AssetDefs[static_cast<size_t>(Tr.Asset)];
		const size_t NumParts = A.Parts.size();
		for (int I = 0; I < Tr.Count; ++I)
		{
			const int G = Tr.FirstGroup + I;
			const double Tau = Tr.TStart + PosMod(T - I * TaktSec - Tr.TStart, Tr.Period);
			double S[6];
			SampleKeys(Tr.Keys, 7, Tau, S);
			const double ZTrack = S[2], Lift = S[4], Aux = S[5];
			const FMat4 Root = Pose(S[0], S[1], ZTrack, S[3]);
			Out.Roots[static_cast<size_t>(G)] = Root;

			Move.assign(NumParts, FVec3());
			Scale.assign(NumParts, 1.0);
			for (const FChannel& C : A.Channels)
			{
				double V = C.K * (C.bLift ? Lift : Aux) + C.B;
				const size_t P = static_cast<size_t>(C.Part);
				if (C.Mode == FChannel::MoveZ)
				{
					Move[P] = FVec3();
					Move[P].Z = C.bRelWorld ? V - ZTrack : V;
				}
				else if (C.Mode == FChannel::MoveY)
				{
					Move[P] = FVec3();
					Move[P].Y = V;
				}
				else
				{
					if (C.bRelGap)
					{
						V += ZTrack;
					}
					Scale[P] = std::max(V, 0.01);
				}
			}
			PartWorlds(A, Root, Move.data(), nullptr, W);

			size_t Slot = static_cast<size_t>(GroupDefs[static_cast<size_t>(G)].FirstSlot);
			const size_t First = Slot;
			for (size_t P = 0; P < NumParts; ++P, ++Slot)
			{
				FSlotState& State = Out.Slots[Slot];
				State.bVisible = true;
				State.World = W[P];
				State.ScaleZ = Scale[P];
			}
			for (const FAttachDef& At : A.Attach)
			{
				FSlotState& State = Out.Slots[Slot++];
				State.bVisible = true;
				State.World = Root * At.Local;
				State.ScaleZ = 1.0;
			}
			for (const FTrackPayload& Pl : Tr.Payload)
			{
				FSlotState& State = Out.Slots[First + static_cast<size_t>(Pl.Slot)];
				State.bVisible = Pl.TOn <= Tau && Tau < Pl.TOff;
				State.World = W[static_cast<size_t>(Pl.BasePart)] * Pl.Local;
				State.ScaleZ = 1.0;
			}
		}
	}
}

void FScene::EvalRobots(double T, FFrame& Out) const
{
	std::vector<FMat4> W;
	std::vector<double> Joints;
	for (const FRobot& R : Robots)
	{
		const FAssetDef& A = AssetDefs[static_cast<size_t>(R.Asset)];
		double X = R.X;
		if (R.bTrack)
		{
			const double Tau = PosMod(T - R.TrTIn, R.TrPeriod);
			const double TA = R.TrStart, TB = R.TrStart + R.TrTrack;
			double F = 0.0;
			if (Tau >= TB)
			{
				F = std::max(0.0, 1.0 - (Tau - TB) / R.TrReturn);
			}
			else if (Tau >= TA)
			{
				F = (Tau - TA) / R.TrTrack;
			}
			X += R.TrDir * R.TrLength * F;
		}
		const FMat4 Root = R.bGantry
			? Translation(X, R.Y, R.Z) * Rotation(2, R.Yaw) * Rotation(0, 180.0)
			: Pose(X, R.Y, R.Z, R.Yaw);
		Out.Roots[static_cast<size_t>(R.Group)] = Root;

		const double Tau = PosMod(T - R.TIn, R.Period);
		double Q[6];
		SampleKeys(R.Keys, 7, Tau, Q);
		Joints.assign(A.Parts.size(), 0.0);
		for (int K = 0; K < 6; ++K)
		{
			Joints[static_cast<size_t>(R.Joint[K])] = Q[K];
		}
		PartWorlds(A, Root, nullptr, Joints.data(), W);
		const FMat4& Flange = W[static_cast<size_t>(R.Joint[5])];

		size_t Slot = static_cast<size_t>(GroupDefs[static_cast<size_t>(R.Group)].FirstSlot);
		for (size_t P = 0; P < A.Parts.size(); ++P, ++Slot)
		{
			Out.Slots[Slot].bVisible = true;
			Out.Slots[Slot].World = W[P];
		}
		Out.Slots[Slot].bVisible = true;
		Out.Slots[Slot++].World = Flange;
		for (const double Z : R.ExtraZ)
		{
			Out.Slots[Slot].bVisible = true;
			Out.Slots[Slot++].World = Pose(X, R.Y, Z, R.Yaw);
		}
		for (const FRobotPayload& Pl : R.Payload)
		{
			const bool bHeld = Between(Tau, Pl.TOn, Pl.TOff);
			FSlotState& Held = Out.Slots[static_cast<size_t>(Pl.HeldSlot)];
			Held.bVisible = bHeld;
			Held.World = Flange * Pl.Grip;
			if (Pl.StagedSlot >= 0)
			{
				FSlotState& Staged = Out.Slots[static_cast<size_t>(Pl.StagedSlot)];
				Staged.bVisible = !bHeld && Between(Tau, Pl.StageFrom, Pl.TOn);
				Staged.World = Pl.Stage;
			}
		}
	}
}

// 차는 계속 흐르지만 사람은 서서 일하다가 차가 반걸음 앞서면 한 걸음 옮긴다. 시작과 끝은 차와 같다.
// Tools/check/scene.py 의 follow_steps 와 같은 규칙이다.
static double FollowSteps(double S, double Dist, double Speed, double& Step)
{
	const double SideStep = 0.5, StepTime = 1.0;
	const int N = std::max(1, static_cast<int>(std::floor(Dist / SideStep + 0.5)));
	const double Length = Dist / N;
	const double U = std::min(std::max(S / Length, 0.0), static_cast<double>(N));
	const double K = std::floor(U);
	const double Width = std::min(1.0, StepTime * Speed / Length);
	const double G = std::min(std::max((U - K - 0.5) / Width + 0.5, 0.0), 1.0);
	Step = G > 0.0 && G < 1.0 ? G : 0.0;
	return Length * (K + G * G * (3.0 - 2.0 * G));
}

FWorkerPose FScene::LineWorkerPose(int Worker, double T) const
{
	const FWorker& W = Workers[static_cast<size_t>(Worker)];
	FWorkerPose P;
	P.X = W.X;
	P.Y = W.Y;
	P.Yaw = W.Yaw;
	P.Pose = W.Pose;
	if (!W.bWalk)
	{
		return P;
	}
	const double Tau = PosMod(T - W.TIn, W.Period);
	const double Dist = W.Speed * W.TWork;
	const double TA = W.TStart, TB = W.TStart + W.TWork;
	P.Pose = -1;
	if (Tau < TA)
	{
		return P;
	}
	if (Tau < TB)
	{
		P.X = W.X + W.Dir * FollowSteps(Dist * (Tau - TA) / W.TWork, Dist, W.Speed, P.Step);
		P.Pose = WorkPose;
		return P;
	}
	const double F = 1.0 - (Tau - TB) * WalkBackSpeed / std::max(Dist, 1e-6);
	if (F <= 0.0)
	{
		return P;
	}
	P.X = W.X + W.Dir * Dist * F;
	P.Yaw = 90.0 - 90.0 * W.Dir + 180.0;
	P.bWalking = true;
	P.Stride = Dist * (1.0 - F);
	return P;
}

void FScene::WorkerParts(const FWorkerPose& P, double Z, double Clock, int Seed, std::vector<FMat4>& Out) const
{
	const FAssetDef& A = AssetDefs[static_cast<size_t>(WorkerAsset)];
	std::vector<double> Joints(A.Parts.size(), 0.0);
	if (P.Pose >= 0)
	{
		for (const FJointValue& J : A.Poses[static_cast<size_t>(P.Pose)].Joints)
		{
			Joints[static_cast<size_t>(J.Part)] = J.Deg;
		}
	}
	if (P.bWalking && bAnimateWalk)
	{
		// 관절은 음수가 앞쪽이다. 왼다리가 앞으로 나갈 때 오른팔이 같이 나간다.
		const double Phase = 2.0 * 3.14159265358979323846 * P.Stride / std::max(A.WalkStride, 0.1);
		const double S = std::sin(Phase), C = std::cos(Phase);
		const double Values[8] = {
			-A.WalkThigh * S, A.WalkThigh * S,
			A.WalkShin * std::max(0.0, C), A.WalkShin * std::max(0.0, -C),
			A.WalkUpperArm * S, -A.WalkUpperArm * S,
			-A.WalkForearm, -A.WalkForearm};
		for (int K = 0; K < 8; ++K)
		{
			if (Gait[K] >= 0)
			{
				Joints[static_cast<size_t>(Gait[K])] = Values[K];
			}
		}
	}
	else if (bAnimateWalk && P.Pose >= 0)
	{
		// 제자리 작업 동작. 두 팔이 번갈아 뻗었다 당기고, 몸통과 고개가 느리게 따라 움직인다.
		// 사람마다 박자와 시작이 달라서 줄지어 선 작업자가 같이 움직이지 않는다.
		const double Beat = 1.6 + 0.11 * (Seed % 7);
		const double Start = 0.9 * (Seed % 11);
		const double W = Clock * Beat + Start;
		const bool bIdle = P.Pose == IdlePose;
		const double Reach = bIdle ? 0.0 : 1.0;
		const double Values[6] = {
			(bIdle ? 1.2 : 3.0) * std::sin(W * 0.45),
			(bIdle ? 6.0 : 7.0) * std::sin(W * 0.31 + 1.3),
			Reach * 11.0 * std::sin(W), Reach * 11.0 * std::sin(W + 2.2),
			Reach * 9.0 * std::sin(W + 0.9), Reach * 9.0 * std::sin(W + 3.1)};
		for (int K = 0; K < 6; ++K)
		{
			if (Motion[K] >= 0)
			{
				double& J = Joints[static_cast<size_t>(Motion[K])];
				J += Values[K];
				if (K >= 4)
				{
					J = std::min(J, -2.0);                  // 팔꿈치는 뒤로 꺾이지 않는다
				}
			}
		}
		if (P.Step > 0.0)
		{
			// 옆으로 한 걸음: 앞 절반에 한 발을 들어 옮기고 뒤 절반에 다른 발을 붙인다
			const int Leg = P.Step < 0.5 ? 0 : 1;
			const double Lift = std::sin(3.14159265358979323846 * (P.Step < 0.5 ? P.Step * 2.0 : P.Step * 2.0 - 1.0));
			if (Gait[Leg] >= 0 && Gait[2 + Leg] >= 0)
			{
				Joints[static_cast<size_t>(Gait[Leg])] -= 24.0 * Lift;
				Joints[static_cast<size_t>(Gait[2 + Leg])] += 44.0 * Lift;
			}
		}
	}
	PartWorlds(A, Pose(P.X, P.Y, Z, P.Yaw), nullptr, Joints.data(), Out);
}

void FScene::EvalWorkers(double T, FFrame& Out, const IWorkerOverride* Override) const
{
	if (WorkerAsset < 0)
	{
		return;
	}
	const FAssetDef& A = AssetDefs[static_cast<size_t>(WorkerAsset)];
	std::vector<FMat4> W;
	for (int I = 0; I < static_cast<int>(Workers.size()); ++I)
	{
		FWorkerPose P;
		if (!Override || !Override->WorkerPose(I, P))
		{
			P = LineWorkerPose(I, T);
		}
		const int G = Workers[static_cast<size_t>(I)].Group;
		Out.Roots[static_cast<size_t>(G)] = Pose(P.X, P.Y, 0.0, P.Yaw);
		WorkerParts(P, 0.0, T, I, W);
		const size_t First = static_cast<size_t>(GroupDefs[static_cast<size_t>(G)].FirstSlot);
		for (size_t S = 0; S < A.Parts.size(); ++S)
		{
			Out.Slots[First + S].bVisible = true;
			Out.Slots[First + S].World = W[S];
		}
	}
}
}
