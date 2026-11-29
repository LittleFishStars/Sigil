import org.antlr.v4.runtime.*;
import org.antlr.v4.runtime.tree.*;
import java.nio.file.*;

/** 冒烟测试：用生成的 Java 解析器解析一个 .sig（或 --header 解析 .ohd）。 */
public class ParseMain {
    public static void main(String[] args) throws Exception {
        if (args.length == 0) {
            System.err.println("用法: ParseMain <file.sig|file.ohd> [--header]");
            System.exit(2);
        }
        boolean header = args.length > 1 && args[1].equals("--header");
        String src = new String(Files.readAllBytes(Paths.get(args[0])), "UTF-8");

        Lexer lexer = header
            ? new SigilHeaderLexer(CharStreams.fromString(src))
            : new SigilLexer(CharStreams.fromString(src));
        final int[] errs = {0};
        lexer.removeErrorListeners();
        lexer.addErrorListener(new BaseErrorListener() {
            @Override public void syntaxError(Recognizer<?,?> r, Object o, int line, int pos, String msg, RecognitionException e) {
                errs[0]++; System.out.println("词法错误 " + line + ":" + pos + " " + msg);
            }
        });

        CommonTokenStream tokens = new CommonTokenStream(lexer);
        Parser parser = header ? new SigilHeaderParser(tokens) : new SigilCore(tokens);
        parser.removeErrorListeners();
        parser.addErrorListener(new BaseErrorListener() {
            @Override public void syntaxError(Recognizer<?,?> r, Object o, int line, int pos, String msg, RecognitionException e) {
                errs[0]++; System.out.println("语法错误 " + line + ":" + pos + " " + msg);
            }
        });

        ParseTree tree = header
            ? ((SigilHeaderParser) parser).header()
            : ((SigilCore) parser).program();

        if (errs[0] > 0) { System.out.println("FAIL"); System.exit(1); }
        System.out.println("OK " + Trees.toStringTree(tree, parser).length() + " chars");
    }
}
