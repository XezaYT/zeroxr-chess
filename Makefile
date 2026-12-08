CXX := clang++
CXXFLAGS := -O3 -std=c++20 -march=armv8.2-a+dotprod -Wall -Wextra -Wno-unused-function -pthread
TARGET := zeroxr
SRCS := src/main.cpp src/board.cpp src/eval.cpp src/nnue.cpp src/search.cpp
HDRS := src/types.hpp src/board.hpp src/eval.hpp src/nnue.hpp src/search.hpp src/uci.hpp

all: $(TARGET)

$(TARGET): $(SRCS) $(HDRS)
	$(CXX) $(CXXFLAGS) -o $(TARGET) $(SRCS)

nnue_train: src/nnue_train.cpp src/board.cpp src/eval.cpp src/nnue.cpp src/search.cpp $(HDRS)
	$(CXX) $(CXXFLAGS) -o nnue_train src/nnue_train.cpp src/board.cpp src/eval.cpp src/nnue.cpp src/search.cpp

texel_tune: src/texel_tune.cpp src/board.cpp $(HDRS)
	$(CXX) $(CXXFLAGS) -o texel_tune src/texel_tune.cpp src/board.cpp

clean:
	rm -f $(TARGET) nnue_train texel_tune

.PHONY: all clean
