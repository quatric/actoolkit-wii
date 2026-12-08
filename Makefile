.SUFFIXES:
ifeq ($(strip $(DEVKITPPC)),)
$(error "Please set DEVKITPPC in your environment. export DEVKITPPC=<path to>devkitPPC")
endif

include $(DEVKITPRO)/libogc2/wii_rules

TARGET   := actoolkit-wii
BUILD    := build
SOURCES  := source libs/imgui
INCLUDES := source libs/imgui

CFLAGS   = -g -O2 -Wall $(MACHDEP) $(INCLUDE)
ASFLAGS  = -g $(MACHDEP) -Wa,-I$(dir $(OUTPUT))data
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti -DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS -DIMGUI_DISABLE_DEMO_WINDOWS
LDFLAGS  = -g $(MACHDEP) -Wl,-Map,$(notdir $@).map
# libpng, libjpeg-turbo, libwebp (+ sharpyuv), zlib: devkitPro portlibs, for the pattern image converter (imgload.c)
LIBS     := -lwiiupdate -lwiiosk -linput-wii -lwiikeyboard -lfat -lwiiuse -lbte -logc -lpng16 -ljpeg -lwebp -lsharpyuv -lz -lm
LIBDIRS  := $(CURDIR)/libs/libwiiupdate $(CURDIR)/libs/libwiiosk $(CURDIR)/libs/libwiiinput

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR  := $(CURDIR)/$(BUILD)
export LD       := $(CXX)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.S)))
export OFILES   := $(CFILES:.c=.o) $(CPPFILES:.cpp=.o) $(SFILES:.S=.o)
export INCLUDE  := $(foreach dir,$(INCLUDES),-iquote $(CURDIR)/$(dir)) -iquote $(CURDIR)/libs/libwiiosk/source \
                   $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                   -I$(LIBOGC_INC) -I$(PORTLIBS_PATH)/ppc/include
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib) -L$(LIBOGC_LIB) -L$(PORTLIBS_PATH)/ppc/lib

.DEFAULT_GOAL := $(BUILD)
.PHONY: $(BUILD) clean host-test libs
# bundled libraries (libs/): input, on-screen keyboard, update check
libs:
	@$(MAKE) --no-print-directory -C libs/libwiiinput LIBOGC=$(DEVKITPRO)/libogc2/wii
	@$(MAKE) --no-print-directory -C libs/libwiiosk LIBOGC_INC=$(DEVKITPRO)/libogc2/wii/include
	@$(MAKE) --no-print-directory -C libs/libwiiupdate

$(BUILD): libs
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@rm -fr libs/*/build libs/*/lib
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).dol

# Host-side checks of the save handler (no Wii needed)
host-test:
	cc -Wall -Isource tests/host_test.c source/save.c source/profiles.c source/data_chars.c source/data_palettes.c source/vff.c -o /tmp/actoolkit-host-test && /tmp/actoolkit-host-test

else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).dol: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)
modeldata.o: $(dir $(OUTPUT))data/models.bin.z $(dir $(OUTPUT))data/pack.bin.z $(dir $(OUTPUT))data/designs.bin.z $(dir $(OUTPUT))data/dlc_items.bin.z

-include $(DEPENDS)

endif
