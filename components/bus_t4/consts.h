#pragma once

#include <cstdint>

namespace esphome::bus_t4 {

// Frame types
enum mes_type : uint8_t {
  CMD = 0x01,
  INF = 0x08,
};

// Control menu
enum cmd_mnu : uint8_t {
  CONTROL = 0x01,
};

// Motion states
enum sub_run_cmd2 : uint8_t {
  STA_OPENING = 0x02,
  STA_CLOSING = 0x03,
  OPENED = 0x04,
  CLOSED = 0x05,
  ENDTIME = 0x06,  // Motion timed out
  STA_PAUSED = 0x07,  // Waiting during the automatic closing pause
  STOPPED = 0x08,
  PART_OPENED = 0x10,
};

// Response errors
enum errors_byte : uint8_t {
  NOERR = 0x00,
  FD = 0xFD,  // Unsupported command
};

// Drive types
enum motor_type : uint8_t {
  SLIDING = 0x01,
  SECTIONAL = 0x02,
  SWING = 0x03,
  BARRIER = 0x04,
  UPANDOVER = 0x05,
};

// Device classes (byte 9)
enum whose_pkt : uint8_t {
  FOR_ALL = 0x00,
  FOR_CU = 0x04,   // Drive controller
  FOR_OXI = 0x0A,  // OXI receiver
};

// Information fields and submenus (byte 10)
enum command_pkt : uint8_t {
  TYPE_M = 0x00,          // Drive type
  INF_STATUS = 0x01,      // Gate state
  WHO = 0x04,             // Discover devices
  MAC = 0x07,             // MAC address
  MAN = 0x08,             // Manufacturer
  PRD = 0x09,             // Product
  INF_SUPPORT = 0x10,     // Supported information requests
  HWR = 0x0A,             // Hardware version
  FRM = 0x0B,             // Firmware version
  DSC = 0x0C,             // Description
  CUR_POS = 0x11,         // Current encoder or timer position
  MAX_OPN = 0x12,         // Maximum encoder travel
  POS_MAX = 0x18,         // Open position
  POS_MIN = 0x19,         // Closed position
  INF_P_OPN1 = 0x21,      // Partial opening 1
  INF_P_OPN2 = 0x22,      // Partial opening 2
  INF_P_OPN3 = 0x23,      // Partial opening 3
  INF_SLOW_OPN = 0x24,    // Opening slowdown
  INF_SLOW_CLS = 0x25,    // Closing slowdown
  OPN_OFFSET = 0x28,      // Opening delay
  CLS_OFFSET = 0x29,      // Closing delay
  OPN_DIS = 0x2A,         // Opening release
  CLS_DIS = 0x2B,         // Closing release
  REV_TIME = 0x31,        // Brief reversal time
  OPN_PWR = 0x4A,         // Opening force
  CLS_PWR = 0x4B,         // Closing force
  SPEED_OPN = 0x42,       // Opening speed
  SPEED_CLS = 0x43,       // Closing speed
  SPEED_SLW_OPN = 0x45,   // Slow opening speed
  SPEED_SLW_CLS = 0x46,   // Slow closing speed
  OUT1 = 0x51,            // Output 1
  OUT2 = 0x52,            // Output 2
  LOCK_TIME = 0x5A,       // Lock duration
  S_CUP_TIME = 0x5C,      // Suction cup duration
  LAMP_TIME = 0x5B,       // Courtesy light duration
  COMM_SBS = 0x61,        // Step-by-step command
  COMM_POPN = 0x62,       // Partial opening command
  COMM_OPN = 0x63,        // Open command
  COMM_CLS = 0x64,        // Close command
  COMM_STP = 0x65,        // Stop command
  COMM_PHOTO = 0x68,      // Photocell
  COMM_PHOTO2 = 0x69,     // Photocell 2
  COMM_PHOTO3 = 0x6A,     // Photocell 3
  COMM_OPN_STP = 0x6B,    // Stop while opening
  COMM_CLS_STP = 0x6C,    // Stop while closing
  IN1 = 0x71,             // Input 1
  IN2 = 0x72,             // Input 2
  IN3 = 0x73,             // Input 3
  IN4 = 0x74,             // Input 4
  COMM_LET_OPN = 0x78,    // Opening obstruction
  COMM_LET_CLS = 0x79,    // Closing obstruction
  AUTOCLS = 0x80,         // Automatic closing
  P_TIME = 0x81,          // Pause duration
  PH_CLS_ON = 0x84,       // Close after photocell clearance
  PH_CLS_VAR = 0x86,      // Photocell closing mode
  PH_CLS_TIME = 0x85,     // Photocell delay
  ALW_CLS_ON = 0x88,      // Always close
  ALW_CLS_VAR = 0x8A,     // Always close mode
  ALW_CLS_TIME = 0x89,    // Always close delay
  STAND_BY_ACT = 0x8C,    // Enable standby
  WAIT_TIME = 0x8D,       // Standby delay
  STAND_BY_MODE = 0x8E,   // Standby mode (0 safety, 1 BlueBus, 2 all)
  START_ON = 0x90,        // Enable start boost
  START_TIME = 0x91,      // Start boost duration
  SLOW_ON = 0xA2,         // Slowdown
  DIS_VAL = 0xA4,         // Disabled position value
  BLINK_ON = 0x94,        // Enable pre-flashing
  BLINK_OPN_TIME = 0x95,  // Pre-flash duration for opening
  BLINK_CLS_TIME = 0x99,  // Pre-flash duration for closing
  OP_BLOCK = 0x9A,        // Motor lock
  KEY_LOCK = 0x9C,        // Button lock
  T_VAL = 0xB1,           // Maintenance threshold in cycles
  P_COUNT = 0xB2,         // Partial cycle count
  C_MAIN = 0xB4,          // Reset maintenance
  DIAG_BB = 0xD0,         // BlueBus diagnostics
  INF_IO = 0xD1,          // Input and output state
  DIAG_PAR = 0xD2,        // Other diagnostics
  MANEUVER_LOG = 0xDA,    // Eight outcome slots, newest slot unknown
  CUR_MAN = 0x02,         // Current manoeuvre
  SUBMNU = 0x04,          // Submenu
  STA = 0xC0,             // Motion status
  MAIN_SET = 0x80,        // Main settings
  RUN = 0x82,             // Execute command
};

// Information requests (byte 11)
enum run_cmd : uint8_t {
  SET = 0xA9,
  GET = 0x99,
  GET_SUPP_CMD = 0x89,
};

// Commands for the RUN submenu (byte 11)
enum control_cmd : uint8_t {
  SBS = 0x01,          // Step by Step
  STOP = 0x02,         // Stop
  OPEN = 0x03,         // Open
  CLOSE = 0x04,        // Close
  P_OPN1 = 0x05,       // Partial opening 1 - pedestrian mode
  P_OPN2 = 0x06,       // Partial opening 2
  P_OPN3 = 0x07,       // Partial opening 3
  RSP = 0x19,          // Interface response confirming command reception
  EVT = 0x29,          // Interface response sending requested information
  P_OPN4 = 0x0B,       // Partial opening 4 - Collective
  P_OPN5 = 0x0C,       // Partial opening 5 - Priority step-by-step
  P_OPN6 = 0x0D,       // Partial opening 6 - Open and lock
  UNLK_OPN = 0x19,     // Unlock and open
  CLS_LOCK = 0x0E,     // Close and lock
  UNLCK_CLS = 0x1A,    // Unlock and close
  LOCK = 0x0F,         // Lock
  UNLOCK = 0x10,       // Unlock
  LIGHT_TIMER = 0x11,  // Lighting timer
  LIGHT_SW = 0x12,     // Light on/off
  HOST_SBS = 0x13,     // Master SBS
  HOST_OPN = 0x14,     // Master open
  HOST_CLS = 0x15,     // Master close
  SLAVE_SBS = 0x16,    // Slave SBS
  SLAVE_OPN = 0x17,    // Slave open
  SLAVE_CLS = 0x18,    // Slave close
  AUTO_ON = 0x1B,      // Auto-opening active
  AUTO_OFF = 0x1C,     // Auto-opening inactive
};

}  // namespace esphome::bus_t4
