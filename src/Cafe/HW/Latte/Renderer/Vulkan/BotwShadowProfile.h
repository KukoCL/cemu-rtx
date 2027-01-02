#pragma once
// Included inside BotwShadowRT. Bracket equivalent native passes so the
// original shadow draws and lighting cost can be subtracted in A/B tests.
struct ShadowProfile
{
	using Clock = std::chrono::steady_clock;
	static constexpr uint32 Slots = 8, Stamps = 7, Window = 120;
	struct Sample
	{
		uint64 submission{};
		double frameMs{}, hostDraws{}, hostDispatch{};
		bool complete{}, rt{};
	};
	Sample slots[Slots]{};
	VkDevice device{};
	VkQueryPool pool{};
	uint64 frame = ~0ull, previousFrame = ~0ull;
	Clock::time_point previous{}, first{}, dispatch{};
	uint32 index{}, samples{}, traced{};
	double intervals[Window]{}, totals[Stamps]{}, draws{}, compute{};
	bool open{}, measuring{};

	void release()
	{
		if (pool) vkDestroyQueryPool(device, pool, nullptr);
		*this = {};
	}

	void collect(const Sample& slot)
	{
		uint64 t[Stamps]{};
		if (!slot.complete || slot.frameMs <= 0. ||
			queryResults(device, pool, index * Stamps, Stamps, sizeof(t), t, sizeof(uint64), VK_QUERY_RESULT_64_BIT)) return;
		intervals[samples] = slot.frameMs;
		totals[0] += slot.frameMs;
		for (uint32 i = 1; i < Stamps; ++i)
			totals[i] += double(t[i] - t[i-1]) * timestampPeriod * 1e-6;
		draws += slot.hostDraws;
		compute += slot.hostDispatch;
		traced += slot.rt;
		if (++samples != Window) return;
		std::sort(std::begin(intervals), std::end(intervals));
		cemuLog_log(LogType::Force, "BOTW shadow profile frame={} traced={}/120 baseFPS={:.2f} ms median={:.3f} p95={:.3f} CPU draws={:.3f} dispatch={:.3f} GPU draws+XFB={:.3f} unpack={:.3f} BLAS+TLAS={:.3f} rays={:.3f} filter={:.3f} lighting={:.3f}",
			frame, traced, Window*1000./totals[0], (intervals[59]+intervals[60])*.5, intervals[113],
			draws/Window, compute/Window, totals[1]/Window, totals[2]/Window, totals[3]/Window,
			totals[4]/Window, totals[5]/Window, totals[6]/Window);
		std::fill_n(totals, Stamps, 0.);
		draws = compute = 0.;
		samples = traced = 0;
	}

	void mark(VkCommandBuffer cmd, uint32 stage)
	{
		if (open) timestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, index * Stamps + stage);
	}

	// Called outside the render pass. A slot is never reset while in flight.
	void begin(VulkanRenderer& r, VkCommandBuffer cmd, uint64 now, bool dump)
	{
		if ((!profile && !diagnostics) || frame == now || !timestamp || !queryResults || !timestampPeriod) return;
		frame = now;
		open = measuring = false;
		if (dump || !r.GetLogicalDevice()) return;
		if (!device)
		{
			device = r.GetLogicalDevice();
			VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
			qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
			qi.queryCount = Slots * Stamps;
			if (vkCreateQueryPool(device, &qi, nullptr, &pool)) pool = {};
		}
		if (!pool) return;
		index = uint32(now % Slots);
		auto& slot = slots[index];
		if (slot.submission && !r.HasCommandBufferFinished(slot.submission)) return;
		collect(slot);
		slot = {};
		slot.submission = r.GetCurrentCommandBufferId();
		first = Clock::now();
		if (previousFrame+1 == now && previousFrame != ~0ull)
			slot.frameMs = std::chrono::duration<double, std::milli>(first-previous).count();
		previous = first;
		previousFrame = now;
		open = true;
		vkCmdResetQueryPool(cmd, pool, index*Stamps, Stamps);
		mark(cmd, 0);
	}

	void startLighting(VulkanRenderer& r, VkCommandBuffer cmd)
	{
		if (!open || measuring || frame != LatteGPUState.frameCounter) return;
		measuring = true;
		dispatch = Clock::now();
		slots[index].hostDraws = std::chrono::duration<double, std::milli>(dispatch-first).count();
		slots[index].submission = r.GetCurrentCommandBufferId();
		mark(cmd, 1);
	}

	void endDispatch(VkCommandBuffer cmd, bool rt)
	{
		if (!measuring) return;
		auto& slot = slots[index];
		slot.rt = rt;
		slot.hostDispatch = std::chrono::duration<double, std::milli>(Clock::now()-dispatch).count();
		if (!rt)
			for (uint32 i=2; i<=4; ++i) mark(cmd, i);
		mark(cmd, 5);
	}

	void finish(VkCommandBuffer cmd)
	{
		if (!measuring) return;
		mark(cmd, 6);
		slots[index].complete = true;
		open = measuring = false;
	}
};
inline ShadowProfile meter;
