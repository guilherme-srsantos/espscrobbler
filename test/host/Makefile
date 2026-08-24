CXX ?= g++
CC ?= gcc
ROOT := ../..
CP := $(ROOT)/lib/chromaprint/src
AJ := $(ROOT)/.pio/libdeps/esp32-s3/ArduinoJson/src

CFLAGS := -O2 -I$(CP) -I$(CP)/3rdparty/kissfft
CXXFLAGS := -O2 -std=c++17 -DUSE_KISSFFT=1 -DUSE_INTERNAL_AVRESAMPLE=1 \
	-I$(ROOT)/src -I$(CP) -I$(CP)/3rdparty/kissfft -I$(AJ)
LDLIBS := -lssl -lcrypto

CP_CXX := $(wildcard $(CP)/*.cpp) $(CP)/utils/base64.cpp
CP_C := $(CP)/3rdparty/kissfft/kiss_fft.c $(CP)/3rdparty/kissfft/kiss_fftr.c \
	$(CP)/avresample/resample2.c
FW_CXX := $(ROOT)/src/acoustid.cpp $(ROOT)/src/lastfm.cpp $(ROOT)/src/fingerprinter.cpp \
	$(ROOT)/src/net_host.cpp

all: scrobble-test

scrobble-test: main.cpp $(CP_CXX) $(CP_C) $(FW_CXX)
	$(CC) $(CFLAGS) -c $(CP_C)
	$(CXX) $(CXXFLAGS) -o $@ main.cpp $(CP_CXX) $(FW_CXX) \
		kiss_fft.o kiss_fftr.o resample2.o $(LDLIBS)

clean:
	rm -f scrobble-test *.o

.PHONY: all clean
