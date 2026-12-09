// 코어가 계산한 장면을 글로 찍는다. compare.py 가 scene.py 결과와 맞춰 본다.
#include "TwinScene.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

static std::string ReadFile(const std::string& Path)
{
	std::ifstream In(Path, std::ios::binary);
	std::stringstream Buf;
	Buf << In.rdbuf();
	return Buf.str();
}

int main(int Argc, char** Argv)
{
	if (Argc < 3)
	{
		std::fprintf(stderr, "usage: dump <repo root> <t> [t ...]\n");
		return 2;
	}
	const std::string Root = Argv[1];
	Twin::FScene Scene;
	std::string Error;
	if (!Scene.Load(ReadFile(Root + "/Content/Data/layout.json"), ReadFile(Root + "/Content/Data/assets.json"), Error))
	{
		std::fprintf(stderr, "load failed: %s\n", Error.c_str());
		return 1;
	}
	Scene.bAnimateWalk = false;
	Twin::FFrame Frame;
	for (int A = 2; A < Argc; ++A)
	{
		const double T = std::atof(Argv[A]);
		Scene.Evaluate(T, Frame);
		std::printf("T %.4f\n", T);
		for (size_t I = 0; I < Scene.Slots().size(); ++I)
		{
			const Twin::FSlot& Slot = Scene.Slots()[I];
			const Twin::FSlotState& State = Frame.Slots[I];
			if (!State.bVisible)
			{
				continue;
			}
			const Twin::FAssetDef& Asset = Scene.Assets()[static_cast<size_t>(Slot.Asset)];
			std::printf("%s|%s|%s", Scene.Groups()[static_cast<size_t>(Slot.Group)].Name.c_str(), Asset.Name.c_str(),
				Asset.Parts[static_cast<size_t>(Slot.Part)].Name.c_str());
			for (int R = 0; R < 3; ++R)
			{
				for (int C = 0; C < 4; ++C)
				{
					std::printf(" %.6f", State.World.M[R][C]);
				}
			}
			std::printf(" %.6f\n", State.ScaleZ);
		}
	}
	return 0;
}
