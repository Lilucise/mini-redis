#ifndef MINI_REDIS
#define MINI_REDIS

#include <string>
#include <unordered_map>

class MiniRedis{
public:
    MiniRedis();
    ~MiniRedis();
    
    void set(std::string key, std::string value);
    void get(const std::string key, std::string& reply);

private:
    std::unordered_map<std::string,std::string> db_;    //key->value
};

#endif