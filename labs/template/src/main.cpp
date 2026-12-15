#include <algorithm>
#include <array>
#include <cstdio>

int main() {
	// Replace this example with your experiment. Keep explicit checks for Release builds.
	std::array values{3, 1, 2};
	std::ranges::sort(values);
	if (values != std::array{1, 2, 3}) {
		std::fputs("Sort failed\n", stderr);
		return 1;
	}

	std::puts("OK");
	return 0;
}
