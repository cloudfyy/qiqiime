// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config/cfgschema.h"

namespace qiqi {

void MergeSettingsConfig(
    QiQiConfig& external,
    const QiQiConfig& baseline,
    const QiQiConfig& local) {
    ForEachConfigField(
        [&external, &baseline, &local](
            const auto& field) {
            if (field.HasSettingsChange(
                    baseline, local)) {
                external.*(
                    field.member) =
                    local.*(
                        field.member);
            }
        });
    ForEachConfigStringField(
        [&external, &baseline, &local](
            const auto& field) {
            if (field.HasSettingsChange(
                    baseline, local)) {
                external.*(
                    field.member) =
                    local.*(
                        field.member);
            }
        });
    if (local.primary_dict_path !=
        baseline.primary_dict_path) {
        external.primary_dict_path =
            local.primary_dict_path;
    }
}

} // namespace qiqi
