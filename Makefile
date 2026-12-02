CC      := gcc
CFLAGS  := -Wall -Wextra -O2 -g -Iinclude -MMD -MP
LDFLAGS :=

OUT_DIR   := output
BUILD_DIR := build

# 两个最终可执行文件（沿用你现有的 output/ 目录）
SENDER_TARGET := $(OUT_DIR)/cam_app
VIEWER_TARGET := $(OUT_DIR)/clientview

# 各自对应的源文件（排除 src/test/ 下的测试代码）
SENDER_SRCS := src/main.c \
               src/V4L2/V4L2_cap.c \
               src/socket/udp_sender.c \
               src/tbf/tbf.c

VIEWER_SRCS := src/client/clientview.c

# 自动映射中间目标文件 (.o) 与头文件依赖 (.d)
SENDER_OBJS := $(patsubst src/%.c, $(BUILD_DIR)/%.o, $(SENDER_SRCS))
VIEWER_OBJS := $(patsubst src/%.c, $(BUILD_DIR)/%.o, $(VIEWER_SRCS))
DEPS        := $(SENDER_OBJS:.o=.d) $(VIEWER_OBJS:.o=.d)

.PHONY: all sender viewer clean

all: $(SENDER_TARGET) $(VIEWER_TARGET)

sender: $(SENDER_TARGET)
viewer: $(VIEWER_TARGET)

$(SENDER_TARGET): $(SENDER_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(VIEWER_TARGET): $(VIEWER_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(BUILD_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD_DIR) $(OUT_DIR)

-include $(DEPS)