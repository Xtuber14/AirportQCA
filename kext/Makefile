#
#  Makefile
#  AirportQCA & QCABluetoothFirmware - Universal Build System
#
#  Builds OpenCore-compatible macOS Kernel Extensions (.kext) with zero SDK library conflicts.
#

SDKROOT ?= $(shell xcrun --show-sdk-path 2>/dev/null || echo "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk")
CC      := clang
CXX     := clang++

ARCH    := x86_64
QCA_PASSIVE_SCAN_TEST ?= 0
QCA_SCAN_TEST ?= $(if $(filter 1,$(QCA_PASSIVE_SCAN_TEST)),passive,ath10k-join)
ifneq ($(words $(filter default passive active ath10k-radio ath10k-passive ath10k-tahoe ath10k-join,$(QCA_SCAN_TEST))),1)
$(error QCA_SCAN_TEST must be default, passive, active, ath10k-radio, ath10k-passive, ath10k-tahoe, or ath10k-join)
endif
QCA_SCAN_FLAGS := -DQCA_PASSIVE_SCAN_TEST=$(if $(filter passive,$(QCA_SCAN_TEST)),1,0) \
	-DQCA_ACTIVE_SCAN_TEST=$(if $(filter active ath10k-radio ath10k-passive ath10k-tahoe ath10k-join,$(QCA_SCAN_TEST)),1,0) \
	-DQCA_ATH10K_RADIO_TEST=$(if $(filter ath10k-radio ath10k-passive ath10k-tahoe ath10k-join,$(QCA_SCAN_TEST)),1,0) \
	-DQCA_ATH10K_PASSIVE_TEST=$(if $(filter ath10k-passive ath10k-tahoe ath10k-join,$(QCA_SCAN_TEST)),1,0) \
	-DQCA_ATH10K_TAHOE_TEST=$(if $(filter ath10k-tahoe,$(QCA_SCAN_TEST)),1,0) \
	-DQCA_NATIVE_JOIN_TEST=$(if $(filter ath10k-join,$(QCA_SCAN_TEST)),1,0)

# Strict Kernel Flags (Prevents any user-space library conflict)
KERNEL_COMMON_FLAGS := \
	-mkernel \
	-arch $(ARCH) \
	-mmacosx-version-min=10.15 \
	-isysroot $(SDKROOT) \
	-I$(SDKROOT)/System/Library/Frameworks/Kernel.framework/Headers \
	-I$(SDKROOT)/System/Library/Frameworks/Kernel.framework/PrivateHeaders \
	-fno-builtin \
	-fno-common \
	-fno-exceptions \
	-fno-stack-protector \
	-mno-red-zone \
	-fstrict-aliasing \
	-DKERNEL \
	-D__APPLE__ \
	-D__IO80211_TARGET=__MAC_26_0 \
	-DIO80211FAMILY_V2 \
	-DAIRPORT_WCL \
	-Wall -Wextra -Wno-unused-parameter \
	-Wno-deprecated-declarations

KERNEL_CFLAGS := \
	$(KERNEL_COMMON_FLAGS) \
	-std=gnu99

KERNEL_CXXFLAGS := \
	$(KERNEL_COMMON_FLAGS) \
	-std=c++14 \
	-fno-rtti \
	-nostdinc++ \
	-Wno-inconsistent-missing-override \
	-Wno-invalid-offsetof

# Linker flags for pure Mach-O 64-bit KEXT bundle
LDFLAGS := \
	-mkernel \
	-arch $(ARCH) \
	-mmacosx-version-min=10.15 \
	-isysroot $(SDKROOT) \
	-nostdlib \
	-Xlinker -kext \
	-Wl,-w \
	-lkmod

BUILD_DIR := ../build
AIRPORT_DIR := AirportQCA
BT_DIR := QCABluetooth

AIRPORT_SRCS := \
	$(AIRPORT_DIR)/AirportQCA_info.c \
	$(AIRPORT_DIR)/AirportQCA.cpp \
	$(AIRPORT_DIR)/AirportQCAInterface.cpp \
	$(AIRPORT_DIR)/AirportQCAEthernetInterface.cpp \
	$(AIRPORT_DIR)/QCAPCIProvider.cpp \
	$(AIRPORT_DIR)/hw/QCAPCIDevice.cpp \
	$(AIRPORT_DIR)/hw/QCACopyEngine.cpp \
	$(AIRPORT_DIR)/hw/QCABMI.cpp \
	$(AIRPORT_DIR)/hw/QCAHTC.cpp \
	$(AIRPORT_DIR)/hw/QCAWMI.cpp \
	$(AIRPORT_DIR)/hw/QCAHTT.cpp \
	$(AIRPORT_DIR)/hw/QCAKernelCrypto.cpp

AIRPORT_OBJS := $(patsubst %.cpp, $(BUILD_DIR)/%.o, $(patsubst %.c, $(BUILD_DIR)/%.o, $(AIRPORT_SRCS)))
AIRPORT_SCAN_MODE := $(BUILD_DIR)/$(AIRPORT_DIR)/scan-mode
AIRPORT_FIRMWARE_C := $(BUILD_DIR)/$(AIRPORT_DIR)/QCAFirmwareData.c
AIRPORT_OBJS += $(BUILD_DIR)/$(AIRPORT_DIR)/QCAFirmwareData.o
AIRPORT_FW_DIR := ../firmware/ath10k/QCA9377/hw1.0
AIRPORT_FW_IMAGE := $(AIRPORT_FW_DIR)/firmware-6.bin
AIRPORT_BOARD_DATA := $(AIRPORT_FW_DIR)/board.bin
AIRPORT_LENOVO_BOARD_DATA := $(AIRPORT_FW_DIR)/board-17aa-0901.bin

BT_SRCS := \
	$(BT_DIR)/QCABluetooth_info.c \
	$(BT_DIR)/QCABluetoothFirmware.cpp \
	$(BT_DIR)/QCAUSBController.cpp

BT_FIRMWARE_C := $(BUILD_DIR)/$(BT_DIR)/QCAFirmwareData.c
BT_OBJS := $(patsubst %.cpp, $(BUILD_DIR)/%.o, $(patsubst %.c, $(BUILD_DIR)/%.o, $(BT_SRCS)))
BT_OBJS += $(BUILD_DIR)/$(BT_DIR)/QCAFirmwareData.o

BT_FW_SOURCE_DIR := ../firmware/qca
BT_RAMPATCH := $(BT_FW_SOURCE_DIR)/rampatch_usb_00000302.bin
BT_NVM := $(BT_FW_SOURCE_DIR)/nvm_usb_00000302.bin

# All supported rampatch files (only those that exist)
BT_RAMPATCH_0200 := $(BT_FW_SOURCE_DIR)/rampatch_usb_00000200.bin
BT_RAMPATCH_0201 := $(BT_FW_SOURCE_DIR)/rampatch_usb_00000201.bin
BT_RAMPATCH_0300 := $(BT_FW_SOURCE_DIR)/rampatch_usb_00000300.bin
BT_RAMPATCH_130200 := $(BT_FW_SOURCE_DIR)/rampatch_usb_00130200.bin
BT_RAMPATCH_130201 := $(BT_FW_SOURCE_DIR)/rampatch_usb_00130201.bin
BT_RAMPATCH_190200 := $(BT_FW_SOURCE_DIR)/rampatch_usb_00190200.bin

# All supported NVM files (only those that exist)
BT_NVM_0200 := $(BT_FW_SOURCE_DIR)/nvm_usb_00000200.bin
BT_NVM_0201 := $(BT_FW_SOURCE_DIR)/nvm_usb_00000201.bin
BT_NVM_0300 := $(BT_FW_SOURCE_DIR)/nvm_usb_00000300.bin
BT_NVM_0302 := $(BT_FW_SOURCE_DIR)/nvm_usb_00000302.bin
BT_NVM_0302_EU := $(BT_FW_SOURCE_DIR)/nvm_usb_00000302_eu.bin
BT_NVM_130200 := $(BT_FW_SOURCE_DIR)/nvm_usb_00130200.bin
BT_NVM_130201 := $(BT_FW_SOURCE_DIR)/nvm_usb_00130201.bin
BT_NVM_130201_GF := $(BT_FW_SOURCE_DIR)/nvm_usb_00130201_gf.bin
BT_NVM_190200 := $(BT_FW_SOURCE_DIR)/nvm_usb_00190200.bin

AIRPORT_KEXT := $(BUILD_DIR)/AirportQCA.kext
AIRPORT_EXEC := $(AIRPORT_KEXT)/Contents/MacOS/AirportQCA
AIRPORT_PLIST := $(AIRPORT_KEXT)/Contents/Info.plist
AIRPORT_NOTICE := $(AIRPORT_KEXT)/Contents/Resources/FIRMWARE-NOTICE.txt
AIRPORT_FW_LICENSE := $(AIRPORT_KEXT)/Contents/Resources/FIRMWARE-LICENSE.txt
BT_KEXT := $(BUILD_DIR)/QCABluetoothFirmware.kext
BT_EXEC := $(BT_KEXT)/Contents/MacOS/QCABluetoothFirmware
BT_PLIST := $(BT_KEXT)/Contents/Info.plist
BT_RESOURCES := $(addprefix $(BT_KEXT)/Contents/Resources/,FIRMWARE-LICENSE.txt FIRMWARE-NOTICE.txt)

.PHONY: all clean airport bluetooth verify force-scan-mode

all: airport bluetooth verify

# -------------------------------------------------------------
# AirportQCA.kext
# -------------------------------------------------------------
airport: $(AIRPORT_EXEC) $(AIRPORT_PLIST) $(AIRPORT_NOTICE) $(AIRPORT_FW_LICENSE)

$(AIRPORT_EXEC): $(AIRPORT_OBJS)
	@echo "==> Linking AirportQCA kernel binary..."
	@mkdir -p $(dir $@)
	$(CXX) $(LDFLAGS) $(AIRPORT_OBJS) -o $@
	@printf '%s\n' "$(QCA_SCAN_TEST)" > $(AIRPORT_SCAN_MODE)

$(AIRPORT_PLIST): $(AIRPORT_DIR)/Info.plist
	@mkdir -p $(dir $@)
	@cp $< $@

$(AIRPORT_NOTICE): $(AIRPORT_FW_DIR)/notice_ath10k_firmware-6.txt
	@mkdir -p $(dir $@)
	@cp $< $@

$(AIRPORT_FW_LICENSE): ../firmware/ath10k/LICENSE.QualcommAtheros_ath10k
	@mkdir -p $(dir $@)
	@cp $< $@

$(BUILD_DIR)/$(AIRPORT_DIR)/%.o: $(AIRPORT_DIR)/%.cpp Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(KERNEL_CXXFLAGS) $(QCA_SCAN_FLAGS) -MMD -MP -I$(AIRPORT_DIR) -I$(AIRPORT_DIR)/include -I$(AIRPORT_DIR)/include/Apple80211 -c $< -o $@

ifneq ($(QCA_SCAN_TEST),$(shell cat $(AIRPORT_SCAN_MODE) 2>/dev/null))
$(AIRPORT_OBJS) $(AIRPORT_EXEC): force-scan-mode
endif

-include $(AIRPORT_OBJS:.o=.d)

$(BUILD_DIR)/$(AIRPORT_DIR)/%.o: $(AIRPORT_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -I$(AIRPORT_DIR) -I$(AIRPORT_DIR)/include -c $< -o $@

$(AIRPORT_FIRMWARE_C): $(AIRPORT_FW_IMAGE) $(AIRPORT_BOARD_DATA) $(AIRPORT_LENOVO_BOARD_DATA) Makefile
	@mkdir -p $(dir $@)
	xxd -i -n qca9377_firmware_6_bin $(AIRPORT_FW_IMAGE) > $@.tmp
	xxd -i -n qca9377_board_bin $(AIRPORT_BOARD_DATA) >> $@.tmp
	xxd -i -n qca9377_board_17aa_0901_bin $(AIRPORT_LENOVO_BOARD_DATA) >> $@.tmp
	mv $@.tmp $@

$(BUILD_DIR)/$(AIRPORT_DIR)/QCAFirmwareData.o: $(AIRPORT_FIRMWARE_C)
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -I$(AIRPORT_DIR) -I$(AIRPORT_DIR)/include -c $< -o $@

# -------------------------------------------------------------
# QCABluetoothFirmware.kext
# -------------------------------------------------------------
bluetooth: $(BT_EXEC) $(BT_PLIST) $(BT_RESOURCES)

$(BT_EXEC): $(BT_OBJS)
	@echo "==> Linking QCABluetoothFirmware kernel binary..."
	@mkdir -p $(dir $@)
	$(CXX) $(LDFLAGS) $(BT_OBJS) -o $@

$(BT_PLIST): $(BT_DIR)/Info.plist
	@mkdir -p $(dir $@)
	@cp $< $@

$(BT_KEXT)/Contents/Resources/%: $(BT_DIR)/%
	@mkdir -p $(dir $@)
	@cp $< $@

$(BUILD_DIR)/$(BT_DIR)/%.o: $(BT_DIR)/%.cpp Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(KERNEL_CXXFLAGS) -MMD -MP -I$(BT_DIR) -c $< -o $@

-include $(BT_OBJS:.o=.d)

$(BUILD_DIR)/$(BT_DIR)/%.o: $(BT_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -I$(BT_DIR) -c $< -o $@

$(BT_FIRMWARE_C): $(BT_RAMPATCH) $(BT_NVM) $(BT_RAMPATCH_0200) $(BT_RAMPATCH_0201) $(BT_RAMPATCH_0300) $(BT_RAMPATCH_130200) $(BT_RAMPATCH_130201) $(BT_RAMPATCH_190200) $(BT_NVM_0200) $(BT_NVM_0201) $(BT_NVM_0300) $(BT_NVM_0302_EU) $(BT_NVM_130200) $(BT_NVM_130201) $(BT_NVM_130201_GF) $(BT_NVM_190200)
	@mkdir -p $(dir $@)
	xxd -i -n qca_rampatch_usb_00000302_bin $(BT_RAMPATCH) > $@.tmp
	xxd -i -n qca_nvm_usb_00000302_bin $(BT_NVM) >> $@.tmp
	xxd -i -n qca_rampatch_usb_00000200_bin $(BT_RAMPATCH_0200) >> $@.tmp
	xxd -i -n qca_rampatch_usb_00000201_bin $(BT_RAMPATCH_0201) >> $@.tmp
	xxd -i -n qca_rampatch_usb_00000300_bin $(BT_RAMPATCH_0300) >> $@.tmp
	xxd -i -n qca_rampatch_usb_00130200_bin $(BT_RAMPATCH_130200) >> $@.tmp
	xxd -i -n qca_rampatch_usb_00130201_bin $(BT_RAMPATCH_130201) >> $@.tmp
	xxd -i -n qca_rampatch_usb_00190200_bin $(BT_RAMPATCH_190200) >> $@.tmp
	xxd -i -n qca_nvm_usb_00000200_bin $(BT_NVM_0200) >> $@.tmp
	xxd -i -n qca_nvm_usb_00000201_bin $(BT_NVM_0201) >> $@.tmp
	xxd -i -n qca_nvm_usb_00000300_bin $(BT_NVM_0300) >> $@.tmp
	xxd -i -n qca_nvm_usb_00000302_eu_bin $(BT_NVM_0302_EU) >> $@.tmp
	xxd -i -n qca_nvm_usb_00130200_bin $(BT_NVM_130200) >> $@.tmp
	xxd -i -n qca_nvm_usb_00130201_bin $(BT_NVM_130201) >> $@.tmp
	xxd -i -n qca_nvm_usb_00130201_gf_bin $(BT_NVM_130201_GF) >> $@.tmp
	xxd -i -n qca_nvm_usb_00190200_bin $(BT_NVM_190200) >> $@.tmp
	mv $@.tmp $@

$(BUILD_DIR)/$(BT_DIR)/QCAFirmwareData.o: $(BT_FIRMWARE_C)
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -I$(BT_DIR) -c $< -o $@

# -------------------------------------------------------------
# Verification against OpenCore requirements
# -------------------------------------------------------------
verify: airport bluetooth
	@echo "=========================================================="
	@echo "Verifying Kext Bundles for OpenCore Compatibility"
	@echo "=========================================================="
	@file $(AIRPORT_KEXT)/Contents/MacOS/AirportQCA
	@file $(BT_KEXT)/Contents/MacOS/QCABluetoothFirmware
	@otool -hv $(AIRPORT_KEXT)/Contents/MacOS/AirportQCA
	@otool -hv $(BT_KEXT)/Contents/MacOS/QCABluetoothFirmware
	@echo "==> Verification completed. Kexts ready for OpenCore EFI."

clean:
	@rm -rf $(BUILD_DIR)
	@echo "==> Cleaned build directory"
