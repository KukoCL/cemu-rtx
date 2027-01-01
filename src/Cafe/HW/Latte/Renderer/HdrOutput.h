#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

namespace HdrOutput
{
	struct Calibration
	{
		int paper = 203;
		int peak = 1000;
		int midtonesEV100 = 0;
		int contrast = 100;
		int vibrance = 100;
		bool botwHighlights = true;
		bool useDisplayPeak = false;
	};

	// The dialog owns the preview. Never serialize unsaved edits or A/B state.
	inline std::atomic<std::shared_ptr<const Calibration>> preview;
	enum class Format { SDR, ScRGB, HDR10 };
	inline std::atomic<Format> format{Format::SDR};
	// Only the main swapchain owns the active HDR10+ display calibration.
	inline std::atomic<float> displayPeak{0.0f};
	inline std::atomic_bool canCapture{false};

	// Matches the std430 block in RendererOuputShader.cpp. Stripe histogram
	// counters to avoid serializing all fragments of a flat background.
	struct Samples
	{
		uint32_t counts[64][65]; // 64 linear bins and an independent peak count
		float nits[180][320];
		uint32_t recoveredPixels[64], maxDelta;
	};
	static_assert(sizeof(Samples) == (64 * 65 + 180 * 320 + 65) * 4);

	struct Frame
	{
		Samples samples;
		int width, height;
		float peak;
	};
	inline std::atomic<std::shared_ptr<const Frame>> latest;
	// Each timer tick requests at most one capture. Zero disables readback.
	inline std::atomic_uint64_t request{0};
}
