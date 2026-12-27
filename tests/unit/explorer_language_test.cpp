// PS5 File Explorer - host test for the in-app French / English switch.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "concept_fixture.hpp"
#include "concepts/concepts.hpp"
#include "core/localization.hpp"
#include "fs/explorer_fs.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unistd.h>

namespace
{
using hui::Action;
using hui::Direction;
using hui::app::Concept;
using hui::testing::ConceptFixture;

class ExplorerLanguageTest : public ConceptFixture
{
  protected:
    void SetUp() override
    {
        char pattern[] = "/tmp/ps5-explorer-lang-XXXXXX";
        const char *created = mkdtemp(pattern);
        ASSERT_NE(created, nullptr);
        root_ = created;
        setenv("PS5_EXPLORER_ROOT", root_.c_str(), 1);
        std::FILE *file = std::fopen((root_ + "/a.txt").c_str(), "wb");
        ASSERT_NE(file, nullptr);
        std::fputs("alpha", file);
        std::fclose(file);
        settings_.language = "fr";
        hui::i18n::current().select("fr");
        design_ = hui::concepts::make_explorer(context_);
        design_->enter();
        send(*design_, idle(), 0.3f);
    }

    void TearDown() override
    {
        design_.reset();
        hui::i18n::current().select("fr");
        unsetenv("PS5_EXPLORER_ROOT");
        if (!root_.empty())
            for (const char *name : {"a.txt"})
            {
                std::string path = root_ + "/" + name;
                remove(path.c_str());
            }
        if (!root_.empty())
            rmdir(root_.c_str());
    }

    std::string root_;
    std::unique_ptr<Concept> design_;
};

TEST_F(ExplorerLanguageTest, MenuSwitchesToEnglishAndBack)
{
    ASSERT_EQ(design_->info().name, std::string("Explorateur de fichiers"));
    send(*design_, press(Action::menu), 0.08f);
    for (int i = 0; i < 7; ++i)
        send(*design_, nav(Direction::down), 0.06f);
    send(*design_, press(Action::confirm), 0.08f);
    EXPECT_EQ(settings_.language, "en");
    EXPECT_EQ(hui::i18n::current().language(), "en");
    EXPECT_TRUE(context_.settings_changed);
    EXPECT_EQ(design_->info().name, std::string("File Explorer"));
    std::string out, error;
    EXPECT_FALSE(hui::fsx::make_directory(root_, ".", out, error));
    EXPECT_NE(error.find("Invalid folder name"), std::string::npos) << error;
    expect_drawable(*design_);

    send(*design_, press(Action::menu), 0.08f);
    for (int i = 0; i < 7; ++i)
        send(*design_, nav(Direction::down), 0.06f);
    send(*design_, press(Action::confirm), 0.08f);
    EXPECT_EQ(settings_.language, "fr");
    EXPECT_EQ(hui::i18n::current().language(), "fr");
    EXPECT_EQ(design_->info().name, std::string("Explorateur de fichiers"));
    expect_drawable(*design_);
}

TEST_F(ExplorerLanguageTest, AboutCracktroDrawsEveryScene)
{
    send(*design_, press(Action::menu), 0.08f);
    for (int i = 0; i < 8; ++i)
        send(*design_, nav(Direction::down), 0.06f);
    send(*design_, press(Action::confirm), 0.12f);
    send(*design_, idle(), 0.6f);
    expect_drawable(*design_);
    for (int scene = 1; scene < 7; ++scene)
    {
        send(*design_, press(Action::north), 0.08f);
        send(*design_, idle(), 0.5f);
        expect_drawable(*design_);
    }
    send(*design_, press(Action::back), 0.08f);
    send(*design_, idle(), 0.1f);
    expect_drawable(*design_);
}

} // namespace
