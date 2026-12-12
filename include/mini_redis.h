/*
    mini_redis是命令/存储层，负责处理命令和存储数据
    db_ 键值数据库
    cmd_table_ 命令表
    aof_fd_ 日志文件fd
    execute_commend 执行命令
*/

#ifndef MINI_REDIS
#define MINI_REDIS

#include <resp.h>

#include <string>
#include <unordered_map>
#include <functional>
#include <vector>

#include <chrono>
#include <algorithm>
#include <iostream>
#include <fcntl.h>    // open + O_* 标志
#include <unistd.h>   // close/write/read/fsync/ssize_t

// 别名，用Handler表示function<string(const vector<string>)&>
using Handler = std::function<std::string(const std::vector<std::string>&)>;

class MiniRedis{
public:
    MiniRedis();    // 构造命令表
    ~MiniRedis();   // 关闭AOF
    bool OpenAof(const std::string& path);                    // 打开Aof文件 
    bool LoadAof(const std::string& path);                    // 加载Aof文件   
    void execute_command(const std::vector<std::string>& argv, std::string& reply, std::string& raw); // 暴露给main的执行命令函数，执行命令并写日志
    
private:
    // 用Entry来同时保存值和过期时间，形成原子变量，每次变化只需要处理Entry
    struct Entry{
        std::string value;                                    // 值
        int64_t expire_at = 0;                                // 过期时间
    };
    using Entry = struct Entry;
    std::unordered_map<std::string, Entry> db_;               // 键值数据库，key->value
    std::unordered_map<std::string, Handler> cmd_table_;      // 命令表，key(cmd)->value(function)
    std::string handle_command(const std::vector<std::string>& argv);    // 读命令表，并调用对应函数

    Entry* find_alive(const std::string& key);                // 检查key对应的Entry是否过期，过期自动删除
    static bool is_expired(const Entry& e);                   // 检查一个Entry是否过期
    static int64_t check_time();                              // 获取当前时间

    int aof_fd_;
    void AppendLog(const std::string& raw);                   // 追加raw到日志    
    static bool IsWriteCommand(const std::string& cmd);       // 判断是否为写命令
};

#endif