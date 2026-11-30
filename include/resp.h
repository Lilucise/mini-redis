#ifndef RESP_H
#define RESP_H

#include <string>
#include <vector>

enum class AgreementResult {OK, Incomplete, Error};
enum class ReadResult {OK, Incomplete, Error};
AgreementResult Agreement(std::string& buf, std::vector<std::string>& argv);

#endif