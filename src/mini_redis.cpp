#include "mini_redis.h"

MiniRedis::MiniRedis(){
    // 构造命令表
    // set命令
    cmd_table_["set"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 3)
            return "-ERR wrong number of arguments for 'set' command\r\n";
        else{
            db_[argv[1]] = argv[2];
            return "+OK\r\n";
        }
    };
    // get命令
    cmd_table_["get"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 2)
            return "-ERR wrong number of arguments for 'set' command\r\n";
        else{
            auto it = db_.find(argv[1]);
            if(it != db_.end()){
                return "$" + std::to_string(it->second.size()) + "\r\n" + it->second + "\r\n";
            }else{
                return "$-1\r\n";
            }
        }
    };
    // del命令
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
    // ping命令
    cmd_table_["ping"] = [this](const std::vector<std::string>& argv) -> std::string {
        if(argv.size() != 1)
            return "-ERR wrong number of arguments for 'set' command\r\n";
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