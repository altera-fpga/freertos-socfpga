#ifndef __SOCFPGA_SMMU_CONFIG__
#define __SOCFPGA_SMMU_CONFIG__

#define ENABLE_SMMU_DMA0    1
#define ENABLE_SMMU_DMA1    1
#define ENABLE_SMMU_SDM     1
#define ENABLE_SMMU_USB2    0
/* USB3.1 DMA is wired through SMMU (DT iommus = <&smmu 7>); enable TBU SID + STE */
#define ENABLE_SMMU_USB3    1
#define ENABLE_SMMU_SDMMC   0
#define ENABLE_SMMU_NAND    0
#define ENABLE_SMMU_ETR     0
#define ENABLE_SMMU_TSN0    0
#define ENABLE_SMMU_TSN1    0
#define ENABLE_SMMU_TSN2    0

#endif
