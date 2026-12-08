#ifndef MINI_REDIS
#define MINI_REDIS

#include <string>
#include <unordered_map>
#include <functional>
#include <vector>

#include <algorithm>

// 别名，用Handler表示function<string(const vector<string>)&>
using Handler = std::function<std::string(const std::vector<std::string>&)>;

// 用Entry来同时保存值和过期时间，形成原子变量，每次变化只需要处理Entry
struct Entry{
    std::string value;  // 值
    int64_t expire_at;  // 过期时间
};

using Entry = struct Entry;

class MiniRedis{
public:
    MiniRedis();    // 构造命令表
    std::string handle_commend(const std::vector<std::string>& argv);    // 读命令表，并调用对应函数

private:
    std::unordered_map<std::string, Handler> cmd_table_;            // 命令表，key(cmd)->value(function)
    std::unordered_map<std::string, Entry> db_;               // 键值数据库，key->value
};

#endif