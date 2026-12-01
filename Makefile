CC = gcc
CFLAGS = -Iinclude -Wall -Wextra -g
TARGET = output/cam_app
# 改成 src/V4L2/ 下的实际文件名（注意大小写）
SRCS = src/main.c \
	src/V4L2/V4L2_cap.c \
	src/socket/udp_sender.c

all: $(TARGET)

$(TARGET): $(SRCS)
	mkdir -p output
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET)

clean:
	rm -rf output/*