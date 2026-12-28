/*
 * @copyright (C) 2026 Nuvoton Technology Corp. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gfx_smpl_common.h"

int gfx_run_sample_op1_feature_query(void)
{
    rt_device_t gfx_dev;
    struct nu_gfx_hw_info hw_info;
    void *h = RT_NULL;

    gfx_demo_printf("\r\n[Op 1] Hardware Capability & Feature Query ...\r\n");
    gfx_demo_printf("  - Library Build Date: %s\r\n", gfx_get_build_date());

    gfx_dev = rt_device_find(NU_GFX_DEV_NAME);
    if (gfx_dev == RT_NULL)
    {
        gfx_demo_printf("[GFXTEST] case=feature_query result=FAIL detail=dev_not_found\r\n");
        return -1;
    }

    if (rt_device_open(gfx_dev, RT_DEVICE_FLAG_RDWR) != RT_EOK)
    {
        gfx_demo_printf("[GFXTEST] case=feature_query result=FAIL detail=dev_open_failed\r\n");
        return -1;
    }

    rt_memset(&hw_info, 0, sizeof(hw_info));
    if (rt_device_control(gfx_dev, NU_GFX_CTRL_GET_HW_INFO, &hw_info) != RT_EOK)
    {
        (void)rt_device_close(gfx_dev);
        gfx_demo_printf("[GFXTEST] case=feature_query result=FAIL detail=ctrl_failed\r\n");
        return -1;
    }
    (void)rt_device_close(gfx_dev);

    uint32_t chip_ident = hw_info.chip_identity;
    uint32_t chip_feature = hw_info.chip_features;
    uint32_t chip_model = hw_info.chip_model;
    uint32_t chip_rev = hw_info.chip_rev;
    uint32_t chip_date = hw_info.chip_date;
    uint32_t chip_time = hw_info.chip_time;
    uint32_t customer_id = hw_info.customer_id;
    uint32_t minor_0 = hw_info.minor_features0;
    uint32_t minor_1 = hw_info.minor_features1;
    uint32_t minor_2 = hw_info.minor_features2;
    uint32_t minor_3 = hw_info.minor_features3;
    uint32_t prod_id = hw_info.product_id;
    uint32_t eco_id = hw_info.eco_id;

    gfx_demo_printf("  [HW INFO] CHIP_IDENTITY (0x18) = 0x%08X\r\n", (unsigned int)chip_ident);
    gfx_demo_printf("  [HW INFO] CHIP_FEATURE  (0x1C) = 0x%08X\r\n", (unsigned int)chip_feature);
    gfx_demo_printf("  [HW INFO] CHIP_MODEL    (0x20) = 0x%08X (NUM=%u)\r\n", (unsigned int)chip_model,
                    (unsigned int)(chip_model & 0xFFFFU));
    gfx_demo_printf("  [HW INFO] CHIP_REV      (0x24) = 0x%08X\r\n", (unsigned int)chip_rev);
    gfx_demo_printf("  [HW INFO] CHIP_DATE     (0x28) = 0x%08X\r\n", (unsigned int)chip_date);
    gfx_demo_printf("  [HW INFO] CHIP_TIME     (0x2C) = 0x%08X\r\n", (unsigned int)chip_time);
    gfx_demo_printf("  [HW INFO] CUSTOMER_ID   (0x30) = 0x%08X\r\n", (unsigned int)customer_id);
    gfx_demo_printf("  [HW INFO] MINOR_FEAT_0  (0x34) = 0x%08X\r\n", (unsigned int)minor_0);
    gfx_demo_printf("  [HW INFO] MINOR_FEAT_1  (0x74) = 0x%08X\r\n", (unsigned int)minor_1);
    gfx_demo_printf("  [HW INFO] MINOR_FEAT_2  (0x84) = 0x%08X\r\n", (unsigned int)minor_2);
    gfx_demo_printf("  [HW INFO] MINOR_FEAT_3  (0x88) = 0x%08X\r\n", (unsigned int)minor_3);
    gfx_demo_printf("  [HW INFO] PRODUCT_ID    (0xA8) = 0x%08X\r\n", (unsigned int)prod_id);
    gfx_demo_printf("  [HW INFO] ECO_ID        (0xE8) = 0x%08X\r\n", (unsigned int)eco_id);

    gfx_demo_printf("  [chipFeatures Bitset Breakdown (MMIO 0x0001C = 0x%08X)]:\r\n", (unsigned int)chip_feature);
    static const struct
    {
        uint8_t bit;
        const char *name;
        const char *desc;
    } s_chip_features_table[32] = {{0, "FAST_CLEAR", "Fast surface clear available"},
                                   {1, "SPECIAL_ANTI_ALIASING", "Special AA (FSAA) support"},
                                   {2, "PIPE_3D", "3D pipeline is present"},
                                   {3, "DXT_TEXTURE_COMPRESS", "DXT texture compression decode"},
                                   {4, "DEBUG_MODE", "Debug registers present"},
                                   {5, "Z_COMPRESSION", "Depth and color buffer compression"},
                                   {6, "YUV420_SCALER", "YUV 4:2:0 support in filter blit / CSC"},
                                   {7, "MSAA", "Multi-Sample Anti-Aliasing"},
                                   {8, "DC", "Integrated display controller"},
                                   {9, "PIPE_2D", "2D drawing engine is present"},
                                   {10, "ETC1_TEXTURE_COMPRESS", "ETC1 texture compression decode"},
                                   {11, "FAST_SCALER", "HD / bilinear hardware scaler present"},
                                   {12, "HIGH_DYNAMIC_RANGE", "High dynamic range (HDR) support"},
                                   {13, "YUV420_TILER", "YUV 4:2:0 tiler memory layout support"},
                                   {14, "MODULE_CG", "Module-level clock gating available"},
                                   {15, "MIN_AREA", "Optimized for minimum die area"},
                                   {16, "NO_EARLY_Z", "No early-Z rejection unit"},
                                   {17, "NO_422_TEXTURE", "No 4:2:2 YUV input (0 = 4:2:2 supported)"},
                                   {18, "BUFFER_INTERLEAVING", "Supports buffer interleaving"},
                                   {19, "BYTE_WRITE_2D", "Supports byte write in 2D engine"},
                                   {20, "NO_SCALER", "No 2D scaler (0 = Scaler present)"},
                                   {21, "YUY2_AVERAGING", "YUY2 averaging support in resolve"},
                                   {22, "HALF_PE_CACHE", "Pixel engine cache is half size"},
                                   {23, "HALF_TX_CACHE", "Texture cache is half size"},
                                   {24, "YUY2_RENDER_TARGET", "YUY2 render target / resolve support"},
                                   {25, "MEM32", "32-bit physical memory addressing"},
                                   {26, "PIPE_VG", "OpenVG vector engine present"},
                                   {27, "VGTS", "OpenVG vector tessellator present"},
                                   {28, "FE20", "Front-End 2.0 command streamer"},
                                   {29, "BYTE_WRITE_3D", "3D pixel engine byte write capability"},
                                   {30, "RS_YUV_TARGET", "Supports resolving into YUV target"},
                                   {31, "32_BIT_INDICES", "Supports 32-bit indexed draw"}};
    for (int b = 0; b < 32; b++)
    {
        int val = (chip_feature >> s_chip_features_table[b].bit) & 1;
        gfx_demo_printf("    - [Bit %02d] %-22s: %s | %s\r\n", s_chip_features_table[b].bit,
                        s_chip_features_table[b].name, val ? "YES (1)" : "NO  (0)", s_chip_features_table[b].desc);
    }

    gfx_demo_printf("\r\n  [MINOR_FEAT_0 Bitset Breakdown (MMIO 0x00034 = 0x%08X)]:\r\n", (unsigned int)minor_0);
    static const struct
    {
        uint8_t bit;
        const char *name;
        const char *desc;
    } s_minor_0_table[32] = {{0, "FLIP_Y", "Y-axis vertical flipping in resolve"},
                             {1, "DUAL_RETURN_BUS", "Dual return bus from HI to clients"},
                             {2, "ENDIANNESS_CONFIG", "Configurable endianness support"},
                             {3, "TEXTURE_8K", "8Kx8K texture dimension support"},
                             {4, "CORRECT_TEX_CONVERTER", "Texture converter correction"},
                             {5, "SPECIAL_MSAA_LOD", "Special LOD calculation with MSAA"},
                             {6, "FAST_CLEAR_FLUSH", "Fast clear cache auto-flush"},
                             {7, "2DPE20", "Pixel Engine 2.0 (PE 2.0) present"},
                             {8, "CORRECT_AUTO_DISABLE", "Correct auto-disable counter"},
                             {9, "RENDERTARGET_8K", "8Kx8K render target buffer support"},
                             {10, "2BITPERTILE", "Two status bits per tile"},
                             {11, "SEPARATE_TILE_STATUS", "Separate tile status in interleaved mode"},
                             {12, "SUPER_TILED", "Super-tile memory layout support"},
                             {13, "VG_20", "OpenVG 2.0 vector pipe updates"},
                             {14, "TS_EXTENDED_COMMANDS", "Extended commands for VG tessellator"},
                             {15, "COMPRESSION_FIFO_FIXED", "Compression FIFO bug fix applied"},
                             {16, "HAS_SIGN_FLOOR_CEIL", "SIGN, FLOOR, CEIL shader instructions"},
                             {17, "VG_FILTER", "OpenVG filter unit available"},
                             {18, "VG_21", "OpenVG 2.1 minor pipeline updates"},
                             {19, "SHADER_HAS_W", "W-coordinate interpolation to shader"},
                             {20, "HAS_SQRT_TRIG", "SQRT, SIN, COS hardware instructions"},
                             {21, "MORE_MINOR_FEATURES", "Chip has Minor Feature 1/2/3 registers"},
                             {22, "MC20", "Memory controller 2.0 with split paths"},
                             {23, "MSAA_SIDEBAND", "MSAA data routed to sideband FIFO"},
                             {24, "BUG_FIXES0", "Hardware silicon bug fixes set 0"},
                             {25, "VAA", "Coverage anti-aliasing support"},
                             {26, "BYPASS_IN_MSAA", "Shader bypass mode with MSAA enabled"},
                             {27, "HZ", "Hierarchical Z-buffer (HZ) support"},
                             {28, "NEW_TEXTURE", "New texture sampling unit"},
                             {29, "2D_A8_TARGET", "2D engine supports A8 alpha target"},
                             {30, "CORRECT_STENCIL", "Correct stencil behavior in depth only"},
                             {31, "ENHANCE_VR", "Enhanced video rasterizer (VR)"}};
    for (int b = 0; b < 32; b++)
    {
        int val = (minor_0 >> s_minor_0_table[b].bit) & 1;
        gfx_demo_printf("    - [Bit %02d] %-22s: %s | %s\r\n", s_minor_0_table[b].bit, s_minor_0_table[b].name,
                        val ? "YES (1)" : "NO  (0)", s_minor_0_table[b].desc);
    }

    gfx_demo_printf("\r\n  [MINOR_FEAT_1 Bitset Breakdown (MMIO 0x00074 = 0x%08X)]:\r\n", (unsigned int)minor_1);
    static const struct
    {
        uint8_t bit;
        const char *name;
        const char *desc;
    } s_minor_1_table[32] = {{0, "RSUV_SWIZZLE", "Resolve UV chroma swizzle support"},
                             {1, "V2_COMPRESSION", "V2 memory compression support"},
                             {2, "VG_DOUBLE_BUFFER", "Double buffering support for VG"},
                             {3, "EXTRA_EVENT_STATES", "Extra event interrupt states"},
                             {4, "NO_STRIPING_NEEDED", "No striping needed on memory paths"},
                             {5, "TEXTURE_STRIDE", "Texture stride and addressing support"},
                             {6, "BUG_FIXES3", "Hardware silicon bug fixes set 3"},
                             {7, "AUTO_DISABLE", "Correct auto-disable counter"},
                             {8, "AUTO_RESTART_TS", "Auto-restart tessellation unit"},
                             {9, "DISABLE_PE_GATING", "Disable pixel engine clock gating"},
                             {10, "L2_WINDOWING", "L2 cache windowing support"},
                             {11, "HALF_FLOAT", "16-bit half-precision float (FP16)"},
                             {12, "PIXEL_DITHER", "Pixel-level hardware color dithering"},
                             {13, "TWO_STENCIL_REFERENCE", "Two stencil reference values support"},
                             {14, "EXTENDED_PIXEL_FORMAT", "Extended pixel format support"},
                             {15, "CORRECT_MIN_MAX_DEPTH", "EEZ and HZ depth calculation correct"},
                             {16, "2D_DITHER", "2D hardware dither & filter+alpha"},
                             {17, "BUG_FIXES5", "Hardware silicon bug fixes set 5"},
                             {18, "NEW_2D", "2D mirror extension (H/V flip blit)"},
                             {19, "NEW_FP", "New floating point arithmetic unit"},
                             {20, "TEXTURE_HALIGN", "Configurable texture horizontal align"},
                             {21, "NON_POWER_OF_TWO", "Enhanced non-power-of-two texture"},
                             {22, "LINEAR_TEXTURE_SUPPORT", "Linear texture layout memory support"},
                             {23, "HALTI0", "Halti 0 texture and vertex features"},
                             {24, "CORRECT_OVERFLOW_VG", "Correct overflow handling in OpenVG"},
                             {25, "NEGATIVE_LOG_FIX", "Negative logarithm calculation fix"},
                             {26, "RESOLVE_OFFSET", "Resolve with offset address support"},
                             {27, "OK_TO_GATE_AXI_CLOCK", "Automatic AXI clock gating support"},
                             {28, "MMU_VERSION", "Hardware MMU memory translation unit"},
                             {29, "WIDE_LINE", "Wide line primitive rasterization"},
                             {30, "BUG_FIXES6", "Hardware silicon bug fixes set 6"},
                             {31, "FC_FLUSH_STALL", "Fast clear flush stall synchronization"}};
    for (int b = 0; b < 32; b++)
    {
        int val = (minor_1 >> s_minor_1_table[b].bit) & 1;
        gfx_demo_printf("    - [Bit %02d] %-22s: %s | %s\r\n", s_minor_1_table[b].bit, s_minor_1_table[b].name,
                        val ? "YES (1)" : "NO  (0)", s_minor_1_table[b].desc);
    }

    gfx_demo_printf("\r\n  [MINOR_FEAT_2 Bitset Breakdown (MMIO 0x00084 = 0x%08X)]:\r\n", (unsigned int)minor_2);
    static const struct
    {
        uint8_t bit;
        const char *name;
        const char *desc;
    } s_minor_2_table[32] = {{0, "LINE_LOOP", "Line loop primitive rendering"},
                             {1, "LOGIC_OP", "Logic raster operations (ROP)"},
                             {2, "SEAMLESS_CUBE_MAP", "Seamless cube map texture filtering"},
                             {3, "SUPERTILED_TEXTURE", "Super-tiled texture memory acceleration"},
                             {4, "LINEAR_PE", "Linear pixel engine rasterization"},
                             {5, "RECT_PRIMITIVE", "Rectangle primitive hardware render"},
                             {6, "COMPOSITION", "Integrated composition engine present"},
                             {7, "CORRECT_AUTO_DISABLE_CNT", "Correct auto-disable counter logic"},
                             {8, "PE_SWIZZLE", "Pixel engine color channel swizzle"},
                             {9, "END_EVENT", "Draw end event interrupt trigger"},
                             {10, "S1S8", "Extended stencil format support"},
                             {11, "HALTI1", "Halti 1 extended texture state block"},
                             {12, "RGB888", "RGB888 24-bit compact format support"},
                             {13, "TX__YUV_ASSEMBLER", "Texture YUV hardware assembler"},
                             {14, "DYNAMIC_FREQ_SCALING", "Dynamic frequency scaling (DFS)"},
                             {15, "TX_FILTER", "Extended texture filter state unit"},
                             {16, "FULL_DIRECTFB", "Full DirectFB acceleration compatibility"},
                             {17, "2D_TILING", "2D tiling layout & single-pass filter"},
                             {18, "THREAD_WALKER_IN_PS", "Pixel shader thread walker engine"},
                             {19, "TILE_FILLER", "Hardware fast tile filler unit"},
                             {20, "YUV_STANDARD", "Standard YUV color matrix conversion"},
                             {21, "2D_MULTI_SOURCE_BLIT", "Up to 4-source multi-layer blit (Op 10)"},
                             {22, "YUV_CONVERSION", "Dedicated hardware YUV conversion unit"},
                             {23, "FLUSH_FIXED_2D", "2D pipeline flush synchronization fix"},
                             {24, "INTERLEAVER", "Multi-channel interleaver engine"},
                             {25, "MIXED_STREAMS", "Mixed command streamer support"},
                             {26, "2D_420_L2CACHE", "Dedicated 2D YUV420 L2 cache controller"},
                             {27, "BUG_FIXES7", "Hardware silicon bug fixes set 7"},
                             {28, "2D_NO_INDEX8_BRUSH", "2D brush index8 mode optimization"},
                             {29, "TEXTURE_TILED_READ", "Texture tiled read status support"},
                             {30, "DECOMPRESS_Z16", "Z16 depth decompression support"},
                             {31, "BUG_FIXES8", "Indexed triangle strip bug fix"}};
    for (int b = 0; b < 32; b++)
    {
        int val = (minor_2 >> s_minor_2_table[b].bit) & 1;
        gfx_demo_printf("    - [Bit %02d] %-22s: %s | %s\r\n", s_minor_2_table[b].bit, s_minor_2_table[b].name,
                        val ? "YES (1)" : "NO  (0)", s_minor_2_table[b].desc);
    }

    gfx_demo_printf("\r\n  [MINOR_FEAT_3 Bitset Breakdown (MMIO 0x00088 = 0x%08X)]:\r\n", (unsigned int)minor_3);
    static const struct
    {
        uint8_t bit;
        const char *name;
        const char *desc;
    } s_minor_3_table[32] = {{0, "ROTATION_STALL_FIX", "Rotation stall silicon fix"},
                             {1, "OCL_ONLY", "OpenCL-only product configuration"},
                             {2, "2D_MULTI_SOURCE_BLT_EX", "8 instead of 4 multi-source blit sources"},
                             {3, "INSTRUCTION_CACHE", "Shader instruction cache"},
                             {4, "GEOMETRY_SHADER", "Geometry shader unit"},
                             {5, "TEX_COMPRESSION_SUPERTILED", "Supertiled texture compression"},
                             {6, "GENERICS", "Generic shader attributes"},
                             {7, "BUG_FIXES9", "Hardware silicon bug fixes set 9"},
                             {8, "FAST_MSAA", "Fast MSAA path"},
                             {9, "WCLIP", "W-clipping"},
                             {10, "BUG_FIXES10", "Hardware silicon bug fixes set 10"},
                             {11, "UNIFIED_SAMPLERS", "Unified sampler architecture"},
                             {12, "BUG_FIXES11", "Hardware silicon bug fixes set 11"},
                             {13, "PERFORMANCE_COUNTERS", "Performance counter block"},
                             {14, "HAS_FAST_TRANSCENDENTALS", "Fast transcendental shader ops"},
                             {15, "BUG_FIXES12", "Hardware silicon bug fixes set 12"},
                             {16, "BUG_FIXES13", "Hardware silicon bug fixes set 13"},
                             {17, "DE_ENHANCEMENTS1", "Drawing engine enhancements 1"},
                             {18, "ACE", "ACE color engine"},
                             {19, "TX_ENHANCEMENTS1", "Texture unit enhancements 1"},
                             {20, "SH_ENHANCEMENTS1", "Shader enhancements 1"},
                             {21, "SH_ENHANCEMENTS2", "Shader enhancements 2"},
                             {22, "PE_ENHANCEMENTS1", "Pixel engine enhancements 1"},
                             {23, "2D_FC_SOURCE", "2D fast-clear source"},
                             {24, "BUG_FIXES_14", "Hardware silicon bug fixes set 14"},
                             {25, "POWER_OPTIMIZATIONS_0", "Power optimizations set 0"},
                             {26, "NEW_HZ", "New hierarchical Z"},
                             {27, "PE_DITHER_FIX", "Pixel engine dither fix"},
                             {28, "DE_ENHANCEMENTS3", "Drawing engine enhancements 3"},
                             {29, "SH_ENHANCEMENTS3", "Shader enhancements 3"},
                             {30, "SH_ENHANCEMENTS4", "Shader enhancements 4"},
                             {31, "TX_ENHANCEMENTS2", "Texture unit enhancements 2"}};
    for (int b = 0; b < 32; b++)
    {
        int val = (minor_3 >> s_minor_3_table[b].bit) & 1;
        gfx_demo_printf("    - [Bit %02d] %-22s: %s | %s\r\n", s_minor_3_table[b].bit, s_minor_3_table[b].name,
                        val ? "YES (1)" : "NO  (0)", s_minor_3_table[b].desc);
    }

    if ((gfx_open(&h) == 0) && (h != RT_NULL))
    {
        int scaling = 0;
        int rot = 0;
        int yuv = 0;
        int multi = 0;

        (void)gfx_query_feature(h, GFX_SCALING, &scaling);
        (void)gfx_query_feature(h, GFX_ROTATION, &rot);
        (void)gfx_query_feature(h, GFX_SRC_YUV, &yuv);
        (void)gfx_query_feature(h, GFX_MULTI_SOURCE_BLT, &multi);
        gfx_demo_printf("  [Driver Query]: Scaling=%s, Rotation=%s, YUV=%s, MultiBlit=%s\r\n", scaling ? "YES" : "NO",
                        rot ? "YES" : "NO", yuv ? "YES" : "NO", multi ? "YES" : "NO");
        (void)gfx_close(h);

        if (scaling && rot && yuv && multi)
        {
            gfx_demo_printf("[GFXTEST] case=feature_query result=PASS detail=all_features_supported\r\n");
            return 0;
        }

        gfx_demo_printf("[GFXTEST] case=feature_query result=FAIL detail=missing_feature\r\n");
        return -1;
    }

    gfx_demo_printf("[GFXTEST] case=feature_query result=FAIL detail=open_failed\r\n");
    return -1;
}
