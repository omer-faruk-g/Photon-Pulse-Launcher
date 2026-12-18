package com.hybridengine.core;

/**
 * v7.2: sürümden bağımsız günlük. slf4j Minecraft'a 1.18'de geldi; 1.14-1.17 ve Legacy Fabric sürümlerinde yok
 * (bu sürümlerde doğrudan slf4j kullanmak NoClassDefFoundError ile oyunu açılışta çökertir). Sıra: slf4j, log4j 2
 * (1.7+ Minecraft), System.out. "{}" yer tutucuları ve sondaki Throwable slf4j'deki gibi çalışır.
 */
public final class Log {
    private interface Sink {
        void log(int level, String msg, Throwable t);
    }

    private static final int DEBUG = 0, INFO = 1, WARN = 2, ERROR = 3;
    private final Sink sink;

    private Log(Sink sink) {
        this.sink = sink;
    }

    public static Log get(String name) {
        try {
            Class.forName("org.slf4j.LoggerFactory", false, Log.class.getClassLoader());
            return new Log(Slf4j.sink(name));
        } catch (Throwable ignored) {
        }
        try {
            Class.forName("org.apache.logging.log4j.LogManager", false, Log.class.getClassLoader());
            return new Log(Log4j.sink(name));
        } catch (Throwable ignored) {
        }
        return new Log((level, msg, t) -> {
            if (level == DEBUG) return;
            final String tag = level == ERROR ? "ERROR" : level == WARN ? "WARN" : "INFO";
            System.out.println("[" + name + "/" + tag + "] " + msg);
            if (t != null) t.printStackTrace(System.out);
        });
    }

    public void debug(String fmt, Object... args) {
        emit(DEBUG, fmt, args);
    }

    public void info(String fmt, Object... args) {
        emit(INFO, fmt, args);
    }

    public void warn(String fmt, Object... args) {
        emit(WARN, fmt, args);
    }

    public void error(String fmt, Object... args) {
        emit(ERROR, fmt, args);
    }

    private void emit(int level, String fmt, Object[] args) {
        Throwable t = null;
        int n = args == null ? 0 : args.length;
        if (n > 0 && args[n - 1] instanceof Throwable th) {
            t = th;
            n--;
        }
        sink.log(level, format(fmt, args, n), t);
    }

    static String format(String fmt, Object[] args, int n) {
        if (fmt == null) return "null";
        if (n == 0) return fmt;
        final StringBuilder b = new StringBuilder(fmt.length() + 16 * n);
        int i = 0, a = 0;
        while (i < fmt.length()) {
            final int at = fmt.indexOf("{}", i);
            if (at < 0 || a >= n) break;
            b.append(fmt, i, at).append(args[a++]);
            i = at + 2;
        }
        return b.append(fmt, i, fmt.length()).toString();
    }

    /** Yalnız slf4j varsa yüklenir (sınıf çözümlemesi tembel). */
    private static final class Slf4j {
        static Sink sink(String name) {
            final org.slf4j.Logger l = org.slf4j.LoggerFactory.getLogger(name);
            return (level, msg, t) -> {
                switch (level) {
                    case DEBUG -> l.debug(msg, t);
                    case INFO -> l.info(msg, t);
                    case WARN -> l.warn(msg, t);
                    default -> l.error(msg, t);
                }
            };
        }
    }

    /** Yalnız log4j 2 varsa yüklenir. */
    private static final class Log4j {
        static Sink sink(String name) {
            final org.apache.logging.log4j.Logger l = org.apache.logging.log4j.LogManager.getLogger(name);
            return (level, msg, t) -> {
                switch (level) {
                    case DEBUG -> l.debug(msg, t);
                    case INFO -> l.info(msg, t);
                    case WARN -> l.warn(msg, t);
                    default -> l.error(msg, t);
                }
            };
        }
    }
}
