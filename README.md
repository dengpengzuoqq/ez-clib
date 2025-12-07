# c_util

从redis\twemcach\libevent中抽取的常用的C工具库。包含有内存分配、网络事件。

## 编译

```sh
	mkdir build && cd build && cmake .. && make
	./bin/test_s > ./log/test_s.log 2>&1 < /dev/null &
```
