// The part of boost::filesystem that piranha's Path uses, on std::filesystem, so a headless build needs no Boost.
#ifndef ENGINE_SIM_SHIM_BOOST_FILESYSTEM_HPP
#define ENGINE_SIM_SHIM_BOOST_FILESYSTEM_HPP

#include <filesystem>
#include <system_error>

namespace boost {
    namespace filesystem {
        class path : public std::filesystem::path {
        public:
            using std::filesystem::path::path;
            path() = default;
            path(const std::filesystem::path &p) : std::filesystem::path(p) {}

            bool is_complete() const { return is_absolute(); }
        };

        inline path operator/(const path &a, const path &b) {
            return path(static_cast<const std::filesystem::path &>(a) / static_cast<const std::filesystem::path &>(b));
        }

        inline bool exists(const path &p) {
            std::error_code ec;
            return std::filesystem::exists(p, ec);
        }

        inline bool equivalent(const path &a, const path &b) {
            std::error_code ec;
            const bool same = std::filesystem::equivalent(a, b, ec);
            return ec ? a.lexically_normal() == b.lexically_normal() : same;
        }
    } /* namespace filesystem */
} /* namespace boost */

#endif /* ENGINE_SIM_SHIM_BOOST_FILESYSTEM_HPP */
