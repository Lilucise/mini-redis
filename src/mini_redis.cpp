#include "mini_redis.h"

static bool all_digits(const std::string& s) {
    // 判断s是不是全是数字字符
    if (s.empty()) return false;
    return std::all_of(s.begin(), s.end(),[](unsigned char c){ return std::isdigit(c); });
}

MiniRedis::MiniRedis(){
    // 构造命令表
    // =====string=====
    // set命令 (set key : value)
    cmd_table_["set"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 3 && argv.size() != 5)
            return "-ERR wrong number of arguments for 'set' command\r\n";
        else if(argv.size() == 5){
            std::string EX = argv[3];
            std::transform(
                EX.begin(),                                
                EX.end(),                                     
                EX.begin(),                                    
                [](unsigned char c){ return std::tolower(c); }
            );
            if(EX != "ex")
                return "-ERR syntax error\r\n";

            // 读取传入的EX
            // EX值必须全数字
            if(!all_digits(argv[4]) || argv[4].size() > 10) return "-ERR value is not an integer or out of range\r\n";
            int64_t exist_time = static_cast<int64_t>(std::stoi(argv[4]));
            if(exist_time <= 0) return "-ERR value is not an integer or out of range\r\n";
            
            // 取当前时间(ms)
            int64_t now_ms = check_time();

            db_[argv[1]] = {argv[2], now_ms + exist_time * 1000};
            return "+OK\r\n";
        }
        else{
            db_[argv[1]] = {argv[2], 0};
            return "+OK\r\n";
        }
    };
    // get命令 (get value by key)
    cmd_table_["get"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 2)
            return "-ERR wrong number of arguments for 'get' command\r\n";
        else{
            auto e = find_alive(argv[1]);
            if(e != nullptr){
                return "$" + std::to_string(e->value.size()) + "\r\n" + e->value + "\r\n";
            }else{
                return "$-1\r\n";
            }
        }
    };
    // del命令 (delete key : value)
    cmd_table_["del"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() < 2)
            return "-ERR wrong number of arguments for 'del' command\r\n";
        else{
            int del_num = 0;
            for(size_t i = 1; i < argv.size(); i++){
                auto it = db_.find(argv[i]);
                if(it != db_.end()){
                    db_.erase(it);
                    del_num++;
                }
            }
            return ":" + std::to_string(del_num) + "\r\n";
        }
    };
    // keys命令 (get significant keys)
    cmd_table_["keys"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 2)
            return "-ERR wrong number of arguments for 'keys' command\r\n";
        std::string body;
        int alive_num = 0;
        for(const auto& [key, value] : db_){
            if(is_expired(value)) continue;
            body += "$" + std::to_string(key.size()) + "\r\n" + key + "\r\n";
            alive_num++;
        }
        return "*" + std::to_string(alive_num) + "\r\n" + body;
    };
    // flushall命令 (delete all key : value)
    cmd_table_["flushall"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 1)
            return "-ERR wrong number of arguments for 'flushall' command\r\n";
        db_.clear();
        return "+OK\r\n";
    };
    // exist命令 (detect if keys exists)
    cmd_table_["exists"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() < 2){
            return "-ERR wrong number of arguments for 'exists' command\r\n";
        }else{
            int exist_num = 0;
            for(size_t i = 1; i < argv.size(); i++){
                auto e = find_alive(argv[i]);
                if(e != nullptr){
                    exist_num++;
                }
            }
            return ":" + std::to_string(exist_num) + "\r\n";
        }
    };
    // append命令 (append value at old value by key)*
    cmd_table_["append"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 3){
            return "-ERR wrong number of arguments for 'append' command\r\n";
        }else{
            auto e = find_alive(argv[1]);
            if(e != nullptr){
                e->value += argv[2];
            }else{
                db_[argv[1]].value = argv[2];
            }
            return ":" + std::to_string(db_[argv[1]].value.size()) + "\r\n";
        }
    };
    // strlen命令 (check lenth of a value by key)
    cmd_table_["strlen"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 2){
            return "-ERR wrong number of arguments for 'strlen' command\r\n";
        }else{
            int len = 0;
            auto e = find_alive(argv[1]);
            if(e != nullptr){
                len = e->value.size();
            }
            return ":" + std::to_string(len) + "\r\n";
        }
    };

    // =====net=====
    // ping命令 (ping server for test)
    cmd_table_["ping"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 1)
            return "-ERR wrong number of arguments for 'ping' command\r\n";
        else{
            return "+PONG\r\n";
        }
    };
    
    // 初始化AOF
    aof_fd_ = -1;
}

MiniRedis::~MiniRedis(){
    if(aof_fd_ >= 0) ::close(aof_fd_);
}

void MiniRedis::execute_command(const std::vector<std::string>& argv, std::string& reply, std::string& raw){
    // 执行、写日志
    if(argv.empty()) return;
    std::string cmd = argv[0];
    // 将命令名改为小写
    std::transform(
        cmd.begin(),
        cmd.end(),
        cmd.begin(),
        [](unsigned char c){ return std::tolower(c); }
    );
    reply = handle_command(argv);
    // 如果成功写入，则增加日志
    if(IsWriteCommand(cmd) && reply[0] != '-')
        AppendLog(raw);
}

std::string MiniRedis::handle_command(const std::vector<std::string>& argv){
    // 查表、执行
    if(argv.empty()) return "";
    std::string cmd = argv[0];
    // 将命令名改为小写
    std::transform(
        cmd.begin(),                                    // 修改起点
        cmd.end(),                                      // 修改终点
        cmd.begin(),                                    // 结果起点
        [](unsigned char c){ return std::tolower(c); }  // 修改方式
    );     
    // find()返回迭代器，如果没找到返回end()
    // 迭代器->sencond就是目标键的值
    auto it = cmd_table_.find(cmd);
    if(it == cmd_table_.end()){
        return "-ERR unknown command " + argv[0] +"\r\n";
    }
    return it->second(argv);    // function(argv)调用function
}

MiniRedis::Entry* MiniRedis::find_alive(const std::string& key){
    auto it = db_.find(key);
    if(it == db_.end()) return nullptr;
    if(is_expired(it->second)){
        db_.erase(it);
        return nullptr;
    }
    return &it->second;
}

bool MiniRedis::is_expired(const Entry& e){
    if(e.expire_at == 0) return false;
    int64_t now_ms = check_time();
    return now_ms >= e.expire_at;
}

int64_t MiniRedis::check_time(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool MiniRedis::OpenAof(const std::string& path){
    aof_fd_ = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    if(aof_fd_ < 0) {
        fprintf(stderr, "[aof] open aof failed\n");
        return false;
    }
    return true;
}

bool MiniRedis::IsWriteCommand(const std::string& cmd){
    return cmd == "set" || cmd == "del" || cmd == "append" || cmd == "flushall";
}

void MiniRedis::AppendLog(const std::string& raw){
    if(aof_fd_ < 0) return;
    ssize_t wr_num = ::write(aof_fd_, raw.data(), raw.size());
    if(wr_num < 0 || wr_num != raw.size()) {
        fprintf(stderr, "[aof] loading aof failed\n");
        return;
    }
    // 可以注释这句用于测试
    ::fsync(aof_fd_);
}

bool MiniRedis::LoadAof(const std::string& path){
    int fd = ::open(path.c_str(), O_RDONLY);
    if(fd < 0) return true;
    
    std::string buf;
    char tmp[4096];
    ssize_t n;
    while((n = ::read(fd, tmp, sizeof(tmp))) > 0){
        buf.append(tmp, n);
        std::vector<std::string> argv;
        AgreementResult prev;
        while( (prev = Agreement(buf, argv)) == AgreementResult::OK){
            handle_command(argv);
        }
        if(prev == AgreementResult::Error){
            fprintf(stderr, "[aof] load aborted: corrupted command in file\n");
            ::close(fd);
            return false;
        }
    }
    ::close(fd);
    if(!buf.empty())
        fprintf(stderr, "[aof] truncated %zu bytes (incomplete tail)\n", buf.size());
    return true;
}