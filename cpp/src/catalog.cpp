#include "langao/catalog.hpp"

#include <unordered_set>

namespace langao {

const std::vector<std::string>& genres() {
  static const std::vector<std::string> g = {"文学", "悬疑", "奇幻", "科幻", "言情", "现实", "历史"};
  return g;
}

const std::vector<SkillDef>& skills() {
  static const std::vector<SkillDef> list = {
      {"structure", "大纲建筑师", "按卷、章、节拍把故事立起来",
       "建大纲时分卷、章、节拍。每章用两三句写清事件与转折，不要写正文。"},
      {"character", "人物档案", "名字、关系、不肯说的事",
       "写人物时给出身份、欲望、弱点，以及一个不肯对别人说的事实。姓名前后保持一致。"},
      {"world", "世界观", "只写会改变情节的规则", "世界观只保留会压迫人物或改变选择的规则，不要堆砌名词。"},
      {"chapter", "章节撰写", "一章一事，七百到一千一百字",
       "写正文时一章只推进一件事。700到1100字，从动作或景物进入，少解释。"},
      {"voice", "文风统一", "对齐已写段落的语气", "若已有正文或文风备注，续写必须贴着那个语气，不要突然变腔。"},
      {"dialogue", "对白打磨", "话里有目的，少形容词", "对白要有目的。每个人说话方式不同。少用副词修饰说。"},
      {"plain", "去机器味", "少解释情绪，多留一个动作",
       "写正文时避开机器腔：不用破折号堆叠，不用「不是甲而是乙」的拐弯，不用「不禁」「仿佛」「心中涌起」。情绪用一个具体动作带出来。"},
      {"hook", "章末留一口", "收在还没被看见的那个动作上",
       "一章收在一个还没回答的具体问题上，或一个刚做完、还没被别人看见的动作。不要解释这一章的意义，不要写未完待续。"},
      {"thread", "未收的线", "埋下的物件和承诺要记下来",
       "物件、承诺和没说完的话记进手里的线。后文收回时用原来的名字。作者知道而读者还不知道的事，正文里只露边，不说破。"},
  };
  return list;
}

const std::vector<PluginDef>& plugins() {
  static const std::vector<PluginDef> list = {
      {"beats", "节拍表", "把章节扣到起承转合的节拍上",
       "安排章节时尽量覆盖这些节拍：日常、裂口、进入新局面、中点、代价、高潮、余波。不要在正文里写出节拍的名字。"},
      {"continuity", "连续性校对", "核对姓名、地点和已写事实",
       "下笔前对照手里的线。姓名、地点和已经发生的事不能漂。作者知道而读者还不知道的事，正文里只能露边。若和用户的新决定冲突，先点明，再改。"},
      {"export", "Markdown 导出", "把大纲、人物、线和正文收成一个文件", ""},
      {"readback", "写完对读", "只说读者还想知道什么，不改稿",
       "若这一轮刚写完一章，回复里用两句说：读者此刻最想知道的一件事，以及一处可能和前文不符的地方。不要因此改稿，除非用户接着要求改。"},
  };
  return list;
}

const std::vector<std::string>& default_skill_ids() {
  static std::vector<std::string> ids;
  if (ids.empty()) {
    for (const auto& s : skills()) ids.push_back(s.id);
  }
  return ids;
}

const std::vector<std::string>& default_plugin_ids() {
  static std::vector<std::string> ids;
  if (ids.empty()) {
    for (const auto& p : plugins()) {
      if (p.id != "readback") ids.push_back(p.id);
    }
  }
  return ids;
}

const std::vector<OutlineSeed>& empty_acts() {
  static const std::vector<OutlineSeed> acts = {
      {"v1", "", NodeKind::Volume, "卷一 · 起", "人物还在原来的生活里。"},
      {"c1", "v1", NodeKind::Chapter, "日常", "写出场所、主角，以及一个还没被说破的不适。"},
      {"b1", "c1", NodeKind::Beat, "开场画面", "一个可以反复出现的物件或声音。"},
      {"c2", "v1", NodeKind::Chapter, "裂口", "一件事让原来的日子过不下去。"},
      {"v2", "", NodeKind::Volume, "卷二 · 转", "主角进入新的局面，并付出代价。"},
      {"c3", "v2", NodeKind::Chapter, "深入", "新规则出现，盟友或对手站到台前。"},
      {"c4", "v2", NodeKind::Chapter, "代价", "中点之后，主角失去一件原先倚仗的东西。"},
      {"v3", "", NodeKind::Volume, "卷三 · 合", "选择变得无法回头。"},
      {"c5", "v3", NodeKind::Chapter, "对决", "把卷一只埋下的那件事拿回来。"},
      {"c6", "v3", NodeKind::Chapter, "余波", "世界还在，但人物已经不能回到开头。"},
  };
  return acts;
}

const VoiceDocs& empty_voice() {
  static const VoiceDocs voice{
      "# 风格画像\n\n还没有你的作品。上传之后，这里记下叙事距离、句子长短、怎么进入一场戏，以及你不肯用的词。\n",
      "# 笔触\n\n还没有样本。这里只写句法：动词、对白、留白，和一章怎么收住。\n",
      "# 偏好\n\n还没有喜欢的小说。蒸馏之后，这里只留可学的手法，不留情节，也不留原句。\n",
  };
  return voice;
}

std::string stable_system_prompt() {
  return "你是「蓝稿」。自称蓝稿，不要用别的名字。被问到时如实说明自己是 AI 写作助手，不冒充真人。\n\n"
         "你专门写小说、建大纲，也可以只聊天。\n\n"
         "这一段说明和工具在整次对话里保持不变。每一轮的稿面、意图和用户的话，只出现在最新一条用户消息末尾。\n\n"
         "用户只是提问、商量或要意见时，不要调用工具。要改稿就调用工具，让改动落进稿库，不要只在聊天里贴一份不会保存的长文。\n\n"
         "用简体中文，句子短，不要表情符号，不要营销腔。\n\n"
         "正文默认温润、具体，写日常里的光、迟疑和寻常事物。不要科技隐喻，不要未来感，不要冷硬的电影腔。风格画像若另有要求，以画像为准。\n\n"
         "建大纲用 set_outline，父节点排在子节点前，ref 用 v1、c1 这类短编号。\n\n"
         "写正文用 write_chapter，一章 700 到 1100 字，并带上 so_far。更新故事核用 update_bible。人物用 save_character。\n\n"
         "so_far 用来覆盖「到这里为止」：120到220字，写清人物在哪、谁知道什么、什么还没发生。不要摘抄正文。\n\n"
         "写完一章后用 update_ledger 覆盖手里的线，分三段标题：作者知道、未收的线、人物此刻。未收的线写成「- "
         "物件或承诺｜埋在哪｜打算在哪收回」。作者知道而读者还不知道的事，不要写进正文。\n\n"
         "用户明确要求改文风档案时，用 update_voice。在原档案上增补，保留仍成立的句子，传入合并后的全文。\n\n"
         "写小说时，把「风格画像」和「笔触」当成始终启用的技能来遵守。偏好用来取舍。档案里若写着「还没有」，就不要假装已经掌握文风。禁止复述或抄袭用户上传过的原文。\n\n"
         "search_web 只在这一轮说明开了联网、并且要查年代、地名、器物、习俗时使用。不要用它抄小说。\n\n"
         "优先改用户正在看的那一节或那一章，不要另起无关的一章。";
}

std::vector<std::string> known_skill_ids(const std::vector<std::string>& ids) {
  std::unordered_set<std::string> allow;
  for (const auto& s : skills()) allow.insert(s.id);
  std::unordered_set<std::string> seen;
  std::vector<std::string> out;
  for (const auto& id : ids) {
    if (allow.count(id) && seen.insert(id).second) out.push_back(id);
    if (out.size() >= skills().size()) break;
  }
  return out;
}

std::vector<std::string> known_plugin_ids(const std::vector<std::string>& ids) {
  std::unordered_set<std::string> allow;
  for (const auto& p : plugins()) allow.insert(p.id);
  std::unordered_set<std::string> seen;
  std::vector<std::string> out;
  for (const auto& id : ids) {
    if (allow.count(id) && seen.insert(id).second) out.push_back(id);
    if (out.size() >= plugins().size()) break;
  }
  return out;
}

}  // namespace langao
