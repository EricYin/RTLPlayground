#pragma once

// The RTL8221B is the first PHY on SMI2. MAC8 selects the bus.
#define BOARD_SMI_TARGET MAC_SDS1
#define BOARD_SMI_LOCAL_MASK 1
#define BOARD_PHY_INIT
#define BOARD_PHY_STATUS
#define BOARD_SERDES_CONFIG
#define BOARD_SERDES_10G_START
#define BOARD_SFP_RATE_POLL
