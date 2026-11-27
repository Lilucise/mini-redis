#include "resp.h"
// 编写完成后迁移到resp.h
#include <string>

// 读取被截断则返回false
bool read_num(const std::string& buf, size_t len, size_t& cur, size_t& target){
    bool n_flag = false;
    std::string num_str;
    while(cur < len){
        if(buf[cur]>='0' && buf[cur]<='9') num_str+=buf[cur];
        else if(buf[cur] == '\n') n_flag = true;
        cur++;
        // 目前只看'\n'
        if(n_flag){
            if(num_str.empty()) return false;
            target = std::stoi(num_str);
            break;
        }
    }
    return n_flag;
}

AgreementResult Agreement(std::string& buf, std::vector<std::string>& argv){
    if(buf.empty()) return AgreementResult::Incomplete;
    char type = buf[0];
    argv.clear();    
    if(type  ==  '*'){
        // 数组解析模式

        // 先读取段数，并把索引放到段开头
        size_t cur_byte = 1;
        std::string para_num_str;
        size_t para_num = 0;

        // 截断处理
        if(!read_num(buf, buf.size(), cur_byte, para_num)) return AgreementResult::Incomplete;

        // 每段读取
        for(size_t cur_para = 0;cur_para < para_num; cur_para++){
            size_t para_len = 0;
            // 数组越界与格式检查
            if(cur_byte >= buf.size() || buf[cur_byte] != '$') return AgreementResult::Error;
            // 取数截断检查
            if(!read_num(buf, buf.size(), cur_byte, para_len)) return AgreementResult::Incomplete;
            
            size_t para_end = cur_byte + para_len;
            if(para_end + 2 > buf.size()) return AgreementResult::Incomplete; // 如果被截断，para_end一定大于buf.size()
            
            std::string word = buf.substr(cur_byte, para_len);
            
            cur_byte = para_end + 2;
            argv.push_back(word);
            // 前面的检查已经覆盖最后没有"\r\n"的情况
        }
        buf.erase(0, cur_byte);
        return  AgreementResult::OK;
    }
    else{
        // inline模式
        size_t cur_byte = 0;
        bool n_flag = false;
        std::string word;
        while(cur_byte < buf.size()){
            switch(buf[cur_byte]){
                case '\n':
                    n_flag = true;
                    break;
                case ' ':
                    if(word.size() != 0) argv.push_back(word);
                    word.clear();
                    break;
                default:
                    word += buf[cur_byte];
            }
            cur_byte++;
            // 目前只看'\n'
            if(n_flag){
                if(word.size() != 0) argv.push_back(word);
                word.clear();
                buf.erase(0,cur_byte);
                return AgreementResult::OK;
            }
        }
        return AgreementResult::Incomplete;
    }
}