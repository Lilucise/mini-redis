#include "resp.h"

constexpr size_t MAX_ARG_LEN = 64ULL * 1024 * 1024;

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
            size_t  val = 0;
            for(char c:num_str){
                val = val * 10 + (c - '0');
                if(val > MAX_ARG_LEN) return false;
            }
            target = val;
            break;
        }
    }
    return n_flag;
}

AgreementResult Agreement(std::string& buf, std::vector<std::string>& argv){
    // 处理空包
    if(buf.empty()) return AgreementResult::Incomplete;

    char type = buf[0];
    argv.clear();    
    if(type  ==  '*'){
        // 数组解析模式

        // 先读取段数，并把索引放到段开头
        size_t cur_byte = 1;
        size_t para_num = 0;

        // 截断处理
        if(!read_num(buf, buf.size(), cur_byte, para_num)) return AgreementResult::Incomplete;
        // 段过多处理
        if(para_num > 1024) return AgreementResult::Error;

        // 每段读取
        for(size_t cur_para = 0;cur_para < para_num; cur_para++){
            size_t para_len = 0;
            // 数组越界与格式检查
            if(cur_byte >= buf.size() || buf[cur_byte] != '$') return AgreementResult::Error;
            // 取数截断检查
            if(!read_num(buf, buf.size(), cur_byte, para_len)) return AgreementResult::Incomplete;
            
            size_t para_end = cur_byte + para_len;
            if(para_len > MAX_ARG_LEN) return AgreementResult::Error;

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
                    if(word.size() > MAX_ARG_LEN) return AgreementResult::Error;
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