#pragma once

#include <string>

#include "optimization_options.h"

namespace backend {

class MIPSGenerator {
public:
	MIPSGenerator() = default;

	void generate(const std::string& irFile, const std::string& outputFile);
	void generate(const std::string& irFile, const std::string& outputFile, const OptimizationOptions& options);
};

} // namespace backend
