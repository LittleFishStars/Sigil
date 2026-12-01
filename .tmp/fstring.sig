let message = fun (text, nick, qq, isGroup, groupId, atSelf) {
    f`用户{nick}({qq}){if isGroup { f"在群{groupId}中" }}发送了消息{if atSelf { f"并@了你" }}:"{text}"，回复一下他`;
};
