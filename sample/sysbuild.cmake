if(SB_CONFIG_NET_CORE_IMAGE_HCI_IPC)
  ExternalZephyrProject_Add(
    APPLICATION hci_ipc
    SOURCE_DIR  ${ZEPHYR_BASE}/samples/bluetooth/hci_ipc
    BOARD       ${SB_CONFIG_NET_CORE_BOARD}
  )
endif()

# nRF7002 DK: the update slot is on the external flash, for MCUboot too.
if((BOARD STREQUAL "nrf7002dk" OR PS_SLOT1_EXTERNAL) AND SB_CONFIG_BOOTLOADER_MCUBOOT)
  set(mcuboot_EXTRA_DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/sysbuild/mcuboot_nrf7002dk.overlay CACHE INTERNAL "")
  set(mcuboot_EXTRA_CONF_FILE ${CMAKE_CURRENT_LIST_DIR}/sysbuild/mcuboot_nrf7002dk.conf CACHE INTERNAL "")
endif()

# Renesas EK-RA8M1 and EK-RA8D1: the boards define no code flash partitions, so
# MCUboot gets the same layout as the application (boards/ra8x1-partitions.dtsi).
if((BOARD STREQUAL "ek_ra8m1" OR BOARD STREQUAL "ek_ra8d1") AND SB_CONFIG_BOOTLOADER_MCUBOOT)
  set(mcuboot_EXTRA_DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/sysbuild/mcuboot_ra8x1.overlay CACHE INTERNAL "")
endif()

# W55RP20-EVB-Pico: MCUboot needs the same partition layout as the application.
if(BOARD STREQUAL "w55rp20_pinscope" AND SB_CONFIG_BOOTLOADER_MCUBOOT)
  set(mcuboot_EXTRA_DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/sysbuild/mcuboot_w55rp20.overlay CACHE INTERNAL "")
  set(conf ${CMAKE_CURRENT_LIST_DIR}/sysbuild/mcuboot_w55rp20.conf)
  # PS_MCUBOOT_DEBUG_CONF: an extra MCUboot config, e.g. its log over USB, for bring-up.
  if(DEFINED ENV{PS_MCUBOOT_DEBUG_CONF})
    list(APPEND conf $ENV{PS_MCUBOOT_DEBUG_CONF})
  endif()
  set(mcuboot_EXTRA_CONF_FILE "${conf}" CACHE INTERNAL "")
endif()

# WIZnet W5500/W6100/W6300-EVB-Pico2 (RP2350, 2 MB of flash) with MCUboot:
# both images get the same layout (boards/rp2350-2m-mcuboot.dtsi).
set(PS_WIZNET_PICO2 w5500_evb_pico2 w6100_evb_pico2 w6300_evb_pico2)
if(BOARD IN_LIST PS_WIZNET_PICO2 AND SB_CONFIG_BOOTLOADER_MCUBOOT)
  set(mcuboot_EXTRA_DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/boards/rp2350-2m-mcuboot.dtsi CACHE INTERNAL "")
  set(${DEFAULT_IMAGE}_EXTRA_DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/boards/rp2350-2m-mcuboot-app.overlay CACHE INTERNAL "")
endif()

# RP2040 and RP2350 boards with MCUboot: one UF2 with MCUboot and the signed
# application, build/pinscope.uf2, to load with picotool. The application's
# own zephyr.uf2 is not signed, and MCUboot does not start it.
if(BOARD STREQUAL "w55rp20_pinscope")
  set(PS_UF2_FAMILY 0xe48bff56)   # rp2040
elseif(BOARD IN_LIST PS_WIZNET_PICO2)
  set(PS_UF2_FAMILY 0xe48bff59)   # rp2350-arm-s
endif()
if(PS_UF2_FAMILY AND SB_CONFIG_BOOTLOADER_MCUBOOT)
  # A target, not a file rule: it runs on every build, so an incremental build
  # never leaves the previous application in pinscope.uf2.
  add_custom_target(pinscope_uf2 ALL
    COMMAND ${PYTHON_EXECUTABLE} ${ZEPHYR_BASE}/scripts/build/mergehex.py
            -o ${CMAKE_BINARY_DIR}/pinscope.hex
            ${CMAKE_BINARY_DIR}/mcuboot/zephyr/zephyr.hex
            ${CMAKE_BINARY_DIR}/${DEFAULT_IMAGE}/zephyr/zephyr.signed.hex
    COMMAND ${PYTHON_EXECUTABLE} ${ZEPHYR_BASE}/scripts/build/uf2conv.py -c -f ${PS_UF2_FAMILY}
            -o ${CMAKE_BINARY_DIR}/pinscope.uf2 ${CMAKE_BINARY_DIR}/pinscope.hex
    DEPENDS mcuboot ${DEFAULT_IMAGE}
    COMMENT "Writing pinscope.uf2: MCUboot and the signed application"
  )
endif()
