CXX ?= g++
CXXFLAGS ?= -O3 -std=c++17 -Wall -Wextra -Wpedantic -fopenmp
# GCC 8/9 on some HPC images keeps std::filesystem in a separate library;
# newer libstdc++ versions accept this flag as a compatibility no-op.
LDLIBS ?= -lstdc++fs

TARGET := bin/kic_regularized
SOURCE := src/kic_regularized.cpp
PR_TARGET := bin/product_revenue_regularized
PR_SOURCE := src/product_revenue_regularized.cpp

.PHONY: all clean

all: $(TARGET) $(PR_TARGET)

$(TARGET): $(SOURCE)
	mkdir -p bin
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDLIBS)

$(PR_TARGET): $(PR_SOURCE)
	mkdir -p bin
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDLIBS)

clean:
	rm -f $(TARGET) $(PR_TARGET)
