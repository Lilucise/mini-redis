#include "mini_redis.h"

MiniRedis::MiniRedis(){
    // 构造命令表
    // =====string=====
    // set命令 (set key : value)
    cmd_table_["set"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 3)
            return "-ERR wrong number of arguments for 'set' command\r\n";
        else{
            db_[argv[1]].value = argv[2];
            return "+OK\r\n";
        }
    };
    // get命令 (get value by key)
    cmd_table_["get"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 2)
            return "-ERR wrong number of arguments for 'set' command\r\n";
        else{
            auto it = db_.find(argv[1]);
            if(it != db_.end()){
                return "$" + std::to_string(it->second.value.size()) + "\r\n" + it->second.value + "\r\n";
            }else{
                return "$-1\r\n";
            }
        }
    };
    // del命令 (delete key : value)
    cmd_table_["del"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() < 2)
            return "-ERR wrong number of arguments for 'set' command\r\n";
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
        if(argv.size() != 2){
            return "-ERR wrong number of arguments for 'keys' command\r\n";
        }else{
            std::string reply = "*" + std::to_string(db_.size()) + "\r\n";
            for(const auto& [key, value] : db_){
                reply += "$" + std::to_string(key.size()) + "\r\n" + key + "\r\n";
            }
            return reply;
        }
    };
    // flushall命令 (delete all key : value)
    cmd_table_["flushall"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 1){
            return "-ERR wrong number of arguments for 'flushall' command\r\n";
        }else{
            db_.clear();
            return "+OK\r\n";
        }
    };
    // exist命令 (detect if keys exists)
    cmd_table_["exists"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() < 2){
            return "-ERR wrong number of arguments for 'exists' command\r\n";
        }else{
            int exist_num = 0;
            for(int i = 1; i < argv.size(); i++){
                auto it = db_.find(argv[i]);
                if(it != db_.end()){
                    exist_num++;
                }
            }
            return ":" + std::to_string(exist_num) + "\r\n";
        }
    };
    // append命令 (append value at old value by key)
    cmd_table_["append"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 3){
            return "-ERR wrong number of arguments for 'append' command\r\n";
        }else{
            auto it = db_.find(argv[1]);
            if(it != db_.end()){
                it->second.value += argv[2];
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
            auto it = db_.find(argv[1]);
            if(it != db_.end()){
                len = it->second.value.size();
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
}

std::string MiniRedis::handle_commend(const std::vector<std::string>& argv){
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
    if(it == cmd_table_.end())
        return "-ERR unknown command " + argv[0] +"\r\n";
    return it->second(argv);    // function(argv)调用function
}