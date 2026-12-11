/*
    resp是一个字节流解析器，可以把一段字节流解析成RESP格式，并以字符串数组形式写入argv
    若输入标准RESP字节流，数组模式会读取一句字节流并解析，将原始字节流存储在raw_out
    若输入inline字节流，inline模式会读取到\r\n，将原始字节流存储在raw_out
    参数：
        std::string& buf，传入的字节流
        std::vector<std::string>& argv，写回的RESP字符串数组
    返回值：
        AgreementResult
        OK表示解析成功
        Incomplete表示字节流不完整，解析未完成
        Error表示解析错误
*/

#ifndef RESP_H
#define RESP_H

#include <string>
#include <vector>

enum class AgreementResult {OK, Incomplete, Error};
enum class ReadResult {OK, Incomplete, Error};
AgreementResult Agreement(std::string& buf, std::vector<std::string>& argv, std::string* raw_out = nullptr);

#endif