// PS5 File Explorer - host tests of the full screen wired to real files.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "concept_fixture.hpp"
#include "concepts/concepts.hpp"
#include "fs/explorer_fs.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <gtest/gtest.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
using hui::Action;
using hui::Direction;
using hui::app::Concept;
using hui::testing::ConceptFixture;

std::string read_all(const std::string &path)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return {};
    std::string data;
    char buffer[1024];
    for (;;)
    {
        const std::size_t got = std::fread(buffer, 1, sizeof(buffer), file);
        if (got == 0)
            break;
        data.append(buffer, got);
    }
    std::fclose(file);
    return data;
}

class ExplorerUiTest : public ConceptFixture
{
  protected:
    void SetUp() override
    {
        char pattern[] = "/tmp/ps5-explorer-ui-XXXXXX";
        const char *created = mkdtemp(pattern);
        ASSERT_NE(created, nullptr);
        root_ = created;
        const char *old = std::getenv("PS5_EXPLORER_ROOT");
        had_root_ = old != nullptr;
        if (had_root_)
            old_root_ = old;
        setenv("PS5_EXPLORER_ROOT", root_.c_str(), 1);
        ASSERT_EQ(mkdir(at("sub").c_str(), 0755), 0);
        ASSERT_EQ(mkdir(at("sub/inner").c_str(), 0755), 0);
        write_file(at("sub/inner/inner.txt"), "inner");
        write_file(at("a.txt"), "alpha");
        write_file(at("b.txt"), "beta");
    }
    void TearDown() override
    {
        if (had_root_)
            setenv("PS5_EXPLORER_ROOT", old_root_.c_str(), 1);
        else
            unsetenv("PS5_EXPLORER_ROOT");
        if (!root_.empty())
        {
            hui::fsx::Job job;
            if (job.start(hui::fsx::JobType::remove, {root_}, "/"))
            {
                for (int i = 0; i < 2000 && !job.finished(); ++i)
                    usleep(1000);
                job.reap();
            }
        }
    }
    std::string at(const std::string &relative) const
    {
        return root_ + "/" + relative;
    }
    static void write_file(const std::string &path, const std::string &text)
    {
        std::FILE *file = std::fopen(path.c_str(), "wb");
        ASSERT_NE(file, nullptr);
        std::fwrite(text.data(), 1, text.size(), file);
        std::fclose(file);
    }
    bool wait_for(const std::function<bool()> &ready, int seconds = 5)
    {
        for (int frame = 0; frame < seconds * 60; ++frame)
        {
            feedback_.clear();
            design_->update(idle(), 1.0f / 60.0f, feedback_);
            if (ready())
                return true;
            usleep(16700);
        }
        return ready();
    }
    void press(Action action)
    {
        send(*design_, this->press_input(action), 0.06f);
    }
    void down()
    {
        send(*design_, nav(Direction::down), 0.06f);
    }
    void right()
    {
        send(*design_, nav(Direction::right), 0.06f);
    }
    static hui::InputFrame press_input(Action action)
    {
        hui::InputFrame input = idle();
        input.pressed = action_bit(action);
        input.held = input.pressed;
        return input;
    }

    std::string root_;
    std::string old_root_;
    bool had_root_ = false;
    std::unique_ptr<Concept> design_;
};

TEST_F(ExplorerUiTest, CopiesIntoAnotherFolder)
{
    design_ = hui::concepts::make_explorer(context_);
    design_->enter();
    send(*design_, idle(), 0.3f);
    // Sorted: sub (folder), a.txt, b.txt. Focus starts on sub.
    press(Action::menu);            // Opens on sub, focus Ouvrir
    down();                         // Copier
    press(Action::confirm);         // Destination picker at the root
    down();                         // Dossier vide? here: sub is first, down wraps nowhere: focus stays sub
    // Pick the root itself with Square (copy here).
    press(Action::west);
    ASSERT_TRUE(wait_for([&] { return std::string(read_all(at("sub (2)/inner/inner.txt"))) == "inner"; }));
    EXPECT_TRUE(hui::fsx::exists(at("sub (2)")));
    EXPECT_TRUE(hui::fsx::exists(at("sub")));
}

TEST_F(ExplorerUiTest, MovesIntoSubfolder)
{
    design_ = hui::concepts::make_explorer(context_);
    design_->enter();
    send(*design_, idle(), 0.3f);
    down();
    down(); // b.txt (after sub, a.txt)
    press(Action::menu);    // b.txt: focus Copier
    down();                 // Déplacer
    press(Action::confirm); // picker at root, focus sub
    press(Action::confirm); // enter sub
    press(Action::west);    // choose sub as destination
    ASSERT_TRUE(wait_for([&] { return hui::fsx::exists(at("sub/b.txt")) && !hui::fsx::exists(at("b.txt")); }));
    EXPECT_EQ(read_all(at("sub/b.txt")), "beta");
}

TEST_F(ExplorerUiTest, DeletesAfterConfirmation)
{
    design_ = hui::concepts::make_explorer(context_);
    design_->enter();
    send(*design_, idle(), 0.3f);
    down(); // a.txt (sub, then a.txt)
    press(Action::menu); // Copier
    down();              // Déplacer
    down();              // Renommer
    down();              // Nouveau dossier
    down();              // Supprimer
    press(Action::confirm); // Confirmation, safe choice Annuler
    EXPECT_TRUE(hui::fsx::exists(at("a.txt")));
    right();               // Supprimer
    press(Action::confirm);
    ASSERT_TRUE(wait_for([&] { return !hui::fsx::exists(at("a.txt")); }));
    EXPECT_TRUE(hui::fsx::exists(at("b.txt")));
}

TEST_F(ExplorerUiTest, CreatesFolderFromPrompt)
{
    design_ = hui::concepts::make_explorer(context_);
    design_->enter();
    send(*design_, idle(), 0.3f);
    press(Action::menu); // sub folder: focus Ouvrir
    down();              // Copier
    down();              // Déplacer
    down();              // Renommer
    down();              // Nouveau dossier
    press(Action::confirm);
    send(*design_, idle(), 0.3f);
    // Down to the Done button in the prompt and submit the prefilled name.
    for (int i = 0; i < 12; ++i)
        down();
    press(Action::confirm);
    send(*design_, idle(), 0.3f);
    EXPECT_TRUE(hui::fsx::path_is_dir(at("Nouveau dossier")));
}

TEST_F(ExplorerUiTest, OpensDetailsAndReturns)
{
    design_ = hui::concepts::make_explorer(context_);
    design_->enter();
    send(*design_, idle(), 0.3f);
    down();
    down(); // b.txt
    press(Action::confirm); // details for a file
    send(*design_, idle(), 0.3f);
    expect_drawable(*design_);
    press(Action::back);
    send(*design_, idle(), 0.3f);
    expect_drawable(*design_);
}

} // namespace
