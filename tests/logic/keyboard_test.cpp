// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <string>
#include <unistd.h>
#include <vector>

#include "base/file.h"
#include "pages/keyboard/keyboard.h"

using namespace settings;

static constexpr const char* kRules = R"(<?xml version="1.0" encoding="UTF-8"?>
<xkbConfigRegistry version="1.1">
  <modelList>
    <model><configItem><name>pc105</name><description>Generic 105-key PC</description></configItem></model>
  </modelList>
  <layoutList>
    <layout>
      <configItem><name>us</name><shortDescription>en</shortDescription><description>English (US)</description></configItem>
      <variantList>
        <variant><configItem><name>intl</name><description>English (US, intl., with dead keys)</description></configItem></variant>
      </variantList>
    </layout>
    <layout>
      <configItem><name>custom</name><description>A user-defined custom Layout</description></configItem>
    </layout>
    <layout>
      <configItem><name>de</name><description>German</description></configItem>
      <variantList>
        <variant><configItem><name>nodeadkeys</name><description>German (no dead keys)</description></configItem></variant>
      </variantList>
    </layout>
    <layout>
      <configItem><name>ad</name><description>catalan &amp; andorra</description></configItem>
    </layout>
  </layoutList>
  <optionList>
    <group><configItem><name>grp</name><description>Switching to another layout</description></configItem></group>
  </optionList>
</xkbConfigRegistry>
)";

TEST(KeyboardLayouts, ReadsPhysicalModelsSeparately)
{
    char path[] = "/tmp/settings-models-XXXXXX";
    const int fd = mkstemp(path);
    ASSERT_GE(fd, 0);
    close(fd);
    ASSERT_TRUE(cutefish::base::file::writeAtomically(path, kRules));
    const auto models = readKeyboardModels(path);
    unlink(path);
    ASSERT_EQ(models.size(), 1u);
    EXPECT_EQ(models[0].id, "pc105");
    EXPECT_EQ(keyboardEntryName(models, "pc105"), "Generic 105-key PC");
    EXPECT_EQ(keyboardEntryName(models, "unknown"), "unknown");
}

TEST(KeyboardLayouts, ReadsLayoutsAndVariantsSortedByName)
{
    char path[] = "/tmp/settings-rules-XXXXXX";
    const int fd = mkstemp(path);
    ASSERT_GE(fd, 0);
    close(fd);
    ASSERT_TRUE(cutefish::base::file::writeAtomically(path, kRules));
    const std::vector<KeyboardLayout> layouts = readKeyboardLayouts(path);
    unlink(path);

    // The custom placeholder is left out; case does not order the names, and
    // a comma sorts before a closing parenthesis, as with QCollator.
    ASSERT_EQ(layouts.size(), 5u);
    EXPECT_EQ(layouts[0].id, "ad");
    EXPECT_EQ(layouts[0].name, "catalan & andorra");
    EXPECT_EQ(layouts[1].id, "us-intl");
    EXPECT_EQ(layouts[1].name, "English (US, intl., with dead keys)");
    EXPECT_EQ(layouts[2].id, "us");
    EXPECT_EQ(layouts[3].id, "de");
    EXPECT_EQ(layouts[4].id, "de-nodeadkeys");
}
