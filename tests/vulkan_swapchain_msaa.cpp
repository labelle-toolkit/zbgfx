#include "../libs/bgfx/src/swapchain_msaa_vk.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(_condition) do { if (!(_condition)) { fprintf(stderr, "line %d: %s\n", __LINE__, #_condition); abort(); } } while (0)
using bgfx::vk::SwapChainMsaaVK;

// bgfx's MSAA table: index 0 = 1x, then X2, X4, X8, X16.
static const VkSampleCountFlags s_samples[] =
{
	VK_SAMPLE_COUNT_1_BIT,
	VK_SAMPLE_COUNT_2_BIT,
	VK_SAMPLE_COUNT_4_BIT,
	VK_SAMPLE_COUNT_8_BIT,
	VK_SAMPLE_COUNT_16_BIT,
};

int main()
{
	const VkSampleCountFlags upTo4 = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_2_BIT | VK_SAMPLE_COUNT_4_BIT;
	// A count the exact format supports is kept.
	CHECK(2 == SwapChainMsaaVK::select(s_samples, 2, upTo4) );
	CHECK(0 == SwapChainMsaaVK::select(s_samples, 0, upTo4) );
	// The device allows 8x/16x but this format stops at 4x: step down.
	CHECK(2 == SwapChainMsaaVK::select(s_samples, 3, upTo4) );
	CHECK(2 == SwapChainMsaaVK::select(s_samples, 4, upTo4) );
	// A gap (4x but no 2x): the next lower supported count.
	const VkSampleCountFlags no2 = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
	CHECK(0 == SwapChainMsaaVK::select(s_samples, 1, no2) );
	CHECK(2 == SwapChainMsaaVK::select(s_samples, 3, no2) );
	// The format query failed (only 1x assumed): no MSAA.
	CHECK(0 == SwapChainMsaaVK::select(s_samples, 4, VK_SAMPLE_COUNT_1_BIT) );
	// Even a format reporting no counts at all never goes below index 0.
	CHECK(0 == SwapChainMsaaVK::select(s_samples, 2, 0) );
	// A collapsed table (s_msaa entries the device lacks are rewritten to the
	// nearest supported count): 8x entry reads 4x, which the format has.
	const VkSampleCountFlags collapsed[] = { VK_SAMPLE_COUNT_1_BIT, VK_SAMPLE_COUNT_2_BIT, VK_SAMPLE_COUNT_4_BIT, VK_SAMPLE_COUNT_4_BIT, VK_SAMPLE_COUNT_4_BIT };
	CHECK(4 == SwapChainMsaaVK::select(collapsed, 4, upTo4) );
	// A caller-owned depth texture (renderer_vk.cpp masks the format's counts
	// with its count): color matches a 2x depth under a 4x request, and with
	// a count the format lacks it ends at 1x, which createAttachments rejects.
	CHECK(1 == SwapChainMsaaVK::select(s_samples, 2, upTo4 & VK_SAMPLE_COUNT_2_BIT) );
	CHECK(0 == SwapChainMsaaVK::select(s_samples, 2, no2 & VK_SAMPLE_COUNT_2_BIT) );

	printf("vulkan swapchain msaa: ok\n");
	return 0;
}
