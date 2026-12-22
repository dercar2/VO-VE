#pragma once

#include "ui_text.hpp"

#include <QString>

#include <memory>

class QTranslator;

namespace vove::ui {

inline constexpr auto translationSourceDigest =
    "5546b96ab73e810d4b281f5cf4db0510ff6c7c80503e8ad14447ef5d9d7c613d";

class TranslationManager final {
  public:
    explicit TranslationManager(const QString &translation_directory = {});
    ~TranslationManager();

    TranslationManager(const TranslationManager &) = delete;
    TranslationManager &operator=(const TranslationManager &) = delete;

    [[nodiscard]] bool activate(AppLanguage language);
    [[nodiscard]] bool available(AppLanguage language) const;
    [[nodiscard]] AppLanguage active_language() const noexcept;
    [[nodiscard]] QString translation_directory() const;

  private:
    [[nodiscard]] QString package_path(AppLanguage language) const;

    QString translationDirectory_;
    std::unique_ptr<QTranslator> translator_;
    AppLanguage activeLanguage_{AppLanguage::english};
};

} // namespace vove::ui
