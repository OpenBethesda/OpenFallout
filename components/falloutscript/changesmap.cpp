#include "changesmap.hpp"

#include <algorithm>

namespace FalloutScript
{
    std::vector<FormId> changesSaveOrder(std::vector<std::pair<FormId, std::uint64_t>> marks)
    {
        std::sort(marks.begin(), marks.end(), [](const auto& a, const auto& b) {
            const std::uint32_t first = a.first % changesMapBuckets;
            const std::uint32_t second = b.first % changesMapBuckets;
            return first != second ? first < second : a.second > b.second;
        });
        std::vector<FormId> order;
        order.reserve(marks.size());
        for (const auto& [form, mark] : marks)
            order.push_back(form);
        return order;
    }

    void writeChangesOrder(SaveWriter& out, const std::vector<FormId>& order)
    {
        out.count(order.size());
        for (const FormId form : order)
            out.form(form);
    }

    std::vector<FormId> readChangesOrder(SaveReader& in)
    {
        std::vector<FormId> order;
        const std::size_t count = in.count(4);
        order.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
            if (const std::optional<FormId> form = in.form())
                order.push_back(*form);
        return order;
    }
}
