// SPDX-License-Identifier: BSD-3-Clause
#include <gtest/gtest.h>
#include <fstream>
#include <filesystem>
#include "pages/wallpaper/wallpapergrid.h"
#include "pages/wallpaper/heicdetails.h"
#include "pagetest.h"
#include "ui/label.h"
#include "ui/scroll_view.h"
#include "ui/window.h"
using namespace cutefish::ui;
using settings::testing::findView;
using cutefish::wallpaper::Asset;

namespace {
std::vector<std::string> labels(View* node)
{
    std::vector<std::string> out;
    if (auto* label = dynamic_cast<Label*>(node))
        out.push_back(label->text());
    for (const auto& child : node->children()) {
        auto list = labels(child.get());
        out.insert(out.end(), list.begin(), list.end());
    }
    return out;
}
TEST(HeicWallpaper, RealTimeAnchorsAndScrollingBeyondFourFrames)
{
    Asset asset;
    asset.name = "six.heic";
    for (int i=0; i<6; ++i) { asset.posters[i] = "/missing-test-image.jpg"; asset.times.emplace_back(i/6.,i); }
    Window window; window.resize({380,220});
    auto block = std::make_unique<settings::HeicDetails>(asset);
    auto* strip = findView<ScrollView>(block.get(),"heic:frames");
    ASSERT_TRUE(strip);
    EXPECT_FALSE(findView(block.get(),"heic:location"));
    EXPECT_EQ(labels(strip),(std::vector<std::string>{"00:00","04:00","08:00","12:00","16:00","20:00"}));
    window.setContentView(std::move(block));
    window.show(); window.grab();
    EXPECT_GT(strip->contentSize().width, strip->geometry().width);
    strip->setScrollPosition({10000,0}); window.grab();
    EXPECT_GT(strip->scrollPosition().x, 0);
    const auto last = settings::testing::windowRect(window, "heic:frame:5");
    EXPECT_GE(last.x, 0); EXPECT_LE(last.x + last.width, 381);
}
TEST(HeicWallpaper, SolarHasLocationAndShowsTimesOnlyAsFallback)
{
    Asset asset;
    asset.name="sun.heic"; asset.posters={{4,"/missing.jpg"},{9,"/missing2.jpg"}};
    asset.solar={{-6,87,4},{52,180,9}}; asset.times={{.27,9}};
    settings::HeicDetails details(asset);
    ASSERT_TRUE(findView(&details,"heic:location"));
    auto* main=findView(&details,"heic:frames");
    ASSERT_TRUE(main);
    const auto text=labels(main);
    ASSERT_EQ(text.size(),2u);
    EXPECT_NE(text[0].find("-6"),std::string::npos);
    EXPECT_NE(text[0].find("87"),std::string::npos);
    auto* fallback=findView(&details,"heic:fallback-frames");
    ASSERT_TRUE(fallback); EXPECT_EQ(labels(fallback),(std::vector<std::string>{"06:28:48"}));
}
TEST(HeicWallpaper, AppearanceOnlyHasNoSolarControls)
{
    Asset asset; asset.name="appearance.heic"; asset.posters={{2,"/l.jpg"},{5,"/d.jpg"}}; asset.light=2; asset.dark=5;
    settings::HeicDetails details(asset);
    EXPECT_FALSE(findView(&details,"heic:location"));
    EXPECT_FALSE(findView(&details,"heic:fallback-frames"));
    auto* main=findView(&details,"heic:frames");
    ASSERT_TRUE(main); EXPECT_TRUE(findView(main,"heic:frame:2")); EXPECT_TRUE(findView(main,"heic:frame:5"));
}
TEST(HeicWallpaper, EveryImportedTileKeepsItsBadgeWhenChoosingAnOrdinaryImage)
{
    namespace fs=std::filesystem;
    char temp[]="/tmp/medusa-heic-ui-XXXXXX";
    ASSERT_TRUE(mkdtemp(temp));
    const fs::path root(temp);
    struct Cleanup { fs::path p; ~Cleanup(){std::error_code ec;fs::remove_all(p,ec);} } cleanup{root};
    std::vector<std::string> paths;
    for(char c : {'a','b'}) {
        const std::string id(64,c); const auto dir=root/id; fs::create_directory(dir);
        std::ofstream(dir/".medusa-heic-v1") << id << '\n';
        std::ofstream(dir/"asset.tsv") << "MEDUSA_HEIC\t1\nn\tTest.heic\nv\t0\tstill-0000.jpg\nd\t0\n";
        std::ofstream(dir/"still-0000.jpg") << "fixture"; std::ofstream(dir/"cover.jpg") << "fixture";
        paths.push_back((dir/"cover.jpg").string());
    }
    paths.push_back((root/"photo.jpg").string());
    std::ofstream(paths.back()) << "fixture";
    settings::WallpaperGrid grid("photos"); grid.setUserLibrary(paths,root.string());
    const auto count=[&](auto&& self,View* view)->int {
        int n=view->isVisible() && view->name()=="wallpaper:heic-badge";
        for(const auto& child:view->children()) n+=self(self,child.get());
        return n;
    };
    for(const auto& selected:paths) {grid.setCurrent(selected,true); EXPECT_EQ(count(count,&grid),2);}
    paths.erase(paths.begin()); grid.setUserLibrary(paths,root.string()); EXPECT_EQ(count(count,&grid),1);
}

}
