include 'bot.sigh';

let massage = fun (text, nick, qq, isGroup, groupId, atSelf) { 
    f`用户{nick}({qq}){if isGroup { f"在群{groupId}中" }}发送了消息{if atSelf { f"并@了你" }}："{text}", 回复一下他, 
    仅输出回复内容, 不要输出任何其他内容, 不要输出任何多余的文字, 
    不要输出任何解释, 不要输出任何前缀, 不要输出任何后缀, 只输出回复内容`
};

when @get_message(text, nick, qq, msgId, isGroup, groupId, atSelf) {
    if isGroup {
        if atSelf {
            @send(
                target = groupId,
                kind = 'group',
                text = @ai(massage(text, nick, qq, isGroup, groupId, atSelf)),
                quote = true,
                quoteId = msgId,
                at = true,
                atUser = qq,
            );
        } else {
            if @ai(
                f`用户{nick}({qq})在群{groupId}中发送了消息："{text}", 你是否想要回复他?
                仅输出true或false, 不要输出任何其他内容, 不要输出任何多余的文字, 
                不要输出任何解释, 不要输出任何前缀, 不要输出任何后缀, 只输出true或false`
            ) == 'true' {
                @send(
                    target = groupId,
                    kind = 'group',
                    text = @ai(massage(text, nick, qq, isGroup, groupId, atSelf)),
                    quote = true,
                    quoteId = msgId,
                    at = true,
                    atUser = qq,
                );
            };
        };
    } else {
        @send(
            target = qq,
            kind = 'private',
            text = @ai(massage(text, nick, qq, isGroup, groupId, atSelf)),
            quote = true,
            quoteId = msgId,
        );
    };
    @chat.save(msgId);
};