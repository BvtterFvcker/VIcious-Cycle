// 6f225b641c5b0708, compute: CS_TransmissionVolumetrics_Tiled_LocalLights. The full grid's march, light
// masks and slice writes, one group per entry of the local-light tile list (from 1aa247ed3653b616); all
// 64 lanes stay at the group meetings even when only one 32-lane half has work.
#define TV_TILED_LOCAL_LIGHTS
#include "water_transmission.hlsli"
