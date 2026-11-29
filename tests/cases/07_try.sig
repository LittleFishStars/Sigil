let caught = '';
try { throw 'boom'; } catch (e) { caught = e.message; };
@print(caught);
caught
