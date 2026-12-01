when @slow(tag) {
    for let i = 0; i < 20000; i++ { };
    @emit('done', tag);
};
