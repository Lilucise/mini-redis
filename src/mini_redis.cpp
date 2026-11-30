#include "mini_redis.h"

MiniRedis::MiniRedis(){}
MiniRedis::~MiniRedis(){}

void MiniRedis::set(const std::string key, const std::string value){
    db_[key] = value;
}

void MiniRedis::get(const std::string key, std::string& reply){
    auto it = db_.find(key);
    if(it != db_.end()){
        reply = "$" + std::to_string(it->second.size()) + "\r\n" + it->second + "\r\n";
    }
    else
        reply = "$-1\r\n";
}