#include "resp.h"
// 编写完成后迁移到resp.h
#include <string>

AgreementResult Agreement(std::string &buf, std::vector<std::string>& argv){
    argv.clear();
    char type = buf[0];
    if(type  ==  '*'){
        // 先读取段数，并把索引放到段开头

        // 每段读取
        for(size_t cur_para = 0;cur_para < para; cur_para++){

        }
    }
    else{
        // inline模式
        size_t cur_byte = 0;
        bool r_flag = false,n_flag = false;
        std::string word;
        while(cur_byte < buf.size()){
            switch(buf[cur_byte]){
                case '\r':
                    r_flag = true;
                    break;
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