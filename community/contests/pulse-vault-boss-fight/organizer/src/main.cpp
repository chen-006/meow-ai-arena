#include "game.hpp"
#include "items.hpp"

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    using duet::Json;

    if (argc == 2 && std::string_view(argv[1]) == "--equipment-catalog") {
        std::cout << duet::equipmentCatalog().dump() << '\n';
        return 0;
    }
    if (argc != 1) {
        std::cerr << "usage: boss_sim [--equipment-catalog]\n";
        return 2;
    }

    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    duet::Game game;
    std::string line;
    while (std::getline(std::cin, line)) {
        Json response;
        try {
            const Json request = Json::parse(line);
            if (!request.is_object() || !request.contains("op") || !request["op"].is_string()) {
                throw std::invalid_argument("op must be a string");
            }
            const auto& op = request["op"].get_ref<const std::string&>();
            if (op == "reset") response = game.reset(request);
            else if (op == "step") response = game.step(request);
            else throw std::invalid_argument("unknown op: " + op);
        } catch (const std::exception& error) {
            response = {{"type", "error"}, {"message", error.what()}};
        }
        std::cout << response.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n' << std::flush;
    }
}
