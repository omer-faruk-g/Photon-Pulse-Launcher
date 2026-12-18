package com.hybridengine.lite;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Member;
import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.UnaryOperator;

/**
 * HybridEngine Lite ad tablosu (hybridengine/lite-names.txt). Sürüme özel adaptörü olmayan Minecraft sürümlerinde oyun
 * sınıflarına derleme zamanında değil, çalışırken yansıma ile ulaşılır. Bir anahtarın satırları sırayla denenir; ilk
 * bulunan üye kullanılır, hiçbiri yoksa anahtar "yok" sayılır ve o özellik sessizce kapanır (oyun etkilenmez).
 *
 * Ad alanları: "i" Fabric intermediary (1.14 - 1.21.11; üretimde çalışma adları budur), "o" Mojang adları (26.x),
 * "l:<sürüm>" Legacy Fabric resmi (official) adları: Mapper ile çalışma adına çevrilir (MappingResolver).
 */
public final class LiteNames {
    /** Resmi addan çalışma adına çeviri (Legacy). Kimlik çeviricisi: ad olduğu gibi kullanılır. */
    public interface Mapper {
        String cls(String dotted);

        String field(String owner, String name, String desc);

        String method(String owner, String name, String desc);
    }

    public static final Mapper IDENTITY = new Mapper() {
        @Override
        public String cls(String dotted) {
            return dotted;
        }

        @Override
        public String field(String owner, String name, String desc) {
            return name;
        }

        @Override
        public String method(String owner, String name, String desc) {
            return name;
        }
    };

    record Row(String key, String ns, String kind, String owner, String name, String desc) {}

    private final Map<String, List<Row>> rows = new HashMap<>();
    private final Map<String, Member> cache = new HashMap<>();
    private final Set<String> missing = new HashSet<>();
    private final Mapper mapper;
    private final ClassLoader loader;

    public LiteNames(String ns, Mapper mapper, ClassLoader loader) {
        this(load(), ns, mapper, loader);
    }

    LiteNames(List<Row> all, String ns, Mapper mapper, ClassLoader loader) {
        this.mapper = mapper;
        this.loader = loader;
        for (Row r : all)
            if (r.ns.equals(ns)) rows.computeIfAbsent(r.key, k -> new ArrayList<>()).add(r);
    }

    /** Tablodaki satırlar (test ve araç için). */
    static List<Row> load() {
        List<Row> out = new ArrayList<>();
        try (InputStream in = LiteNames.class.getResourceAsStream("/hybridengine/lite-names.txt")) {
            if (in == null) return out;
            BufferedReader r = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8));
            for (String line; (line = r.readLine()) != null;) {
                if (line.isEmpty() || line.startsWith("#")) continue;
                String[] p = line.split("\t", -1);
                if (p.length == 6) out.add(new Row(p[0], p[1], p[2], p[3], p[4], p[5]));
            }
        } catch (IOException ignored) {
            // tablo okunamazsa Lite yalnızca motor + analiz olarak çalışır
        }
        return out;
    }

    /** Tabloda bu ad alanı için hiç satır var mı (Legacy: sürüm tabloda mı). */
    public boolean any() {
        return !rows.isEmpty();
    }

    public boolean has(String key) {
        return member(key) != null;
    }

    /** Anahtarın çözülmüş üyesi (Method, Field ya da Constructor); yoksa null. */
    public synchronized Member member(String key) {
        Member m = cache.get(key);
        if (m != null || missing.contains(key)) return m;
        for (Row r : rows.getOrDefault(key, List.of())) {
            try {
                m = resolve(r);
            } catch (Throwable t) {  // sınıf yok, bağlantı hatası...
                m = null;
            }
            if (m != null) break;
        }
        if (m == null) missing.add(key);
        else cache.put(key, m);
        return m;
    }

    public Method method(String key) {
        return member(key) instanceof Method m ? m : null;
    }

    /** Alanı okur (statik alanda target null); anahtar yoksa ya da hata olursa null. */
    public Object get(String key, Object target) {
        if (!(member(key) instanceof Field f)) return null;
        try {
            return f.get(target);
        } catch (Throwable t) {
            return null;
        }
    }

    /** v7.4: anahtar alan da olabilir, argümansız yöntem de (sürüme göre): değeri döndürür; yoksa null. */
    public Object value(String key, Object target) {
        Member m = member(key);
        try {
            if (m instanceof Field f) return f.get(target);
            if (m instanceof Method mm) return mm.invoke(target);
        } catch (Throwable t) {
            return null;
        }
        return null;
    }

    /** Yöntemi çağırır ya da kurucuyla nesne üretir; anahtar yoksa ya da hata olursa null. */
    public Object call(String key, Object target, Object... args) {
        Member m = member(key);
        try {
            if (m instanceof Method mm) return mm.invoke(target, args);
            if (m instanceof Constructor<?> c) return c.newInstance(args);
        } catch (Throwable t) {
            return null;
        }
        return null;
    }

    /** Sahip sınıfın tablo adı: intermediary kısa adlarına ("class_310") paket eklenir; resmi adlar olduğu gibi. */
    private static String rawOwner(Row r) {
        return r.ns.equals("i") && !r.owner.contains(".") ? "net.minecraft." + r.owner : r.owner;
    }

    private String owner(Row r) {
        return r.ns.startsWith("l:") ? mapper.cls(rawOwner(r)) : rawOwner(r);
    }

    private Class<?> cls(String runtimeDotted) throws ClassNotFoundException {
        return Class.forName(runtimeDotted, false, loader);
    }

    private Member resolve(Row r) throws ReflectiveOperationException {
        Class<?> owner = cls(owner(r));
        boolean legacy = r.ns.startsWith("l:");
        String rawOwner = rawOwner(r);
        switch (r.kind) {
            case "f", "sf" -> {
                String name = legacy ? mapper.field(rawOwner, r.name, r.desc) : r.name;
                Field f = findField(owner, name);
                if (f == null) return null;
                f.setAccessible(true);
                return f;
            }
            case "c" -> {
                Constructor<?> c = owner.getDeclaredConstructor(params(r.desc, legacy));
                c.setAccessible(true);
                return c;
            }
            default -> {
                String name = legacy ? mapper.method(rawOwner, r.name, r.desc) : r.name;
                Method m = findMethod(owner, name, params(r.desc, legacy), new HashSet<>());
                if (m == null) return null;
                m.setAccessible(true);
                return m;
            }
        }
    }

    private static Field findField(Class<?> c, String name) {
        for (; c != null; c = c.getSuperclass())
            for (Field f : c.getDeclaredFields())
                if (f.getName().equals(name)) return f;
        return null;
    }

    private static Method findMethod(Class<?> c, String name, Class<?>[] params, Set<Class<?>> seen) {
        if (c == null || !seen.add(c)) return null;
        for (Method m : c.getDeclaredMethods())
            if (m.getName().equals(name) && java.util.Arrays.equals(m.getParameterTypes(), params)) return m;
        Method m = findMethod(c.getSuperclass(), name, params, seen);
        for (Class<?> i : c.getInterfaces())
            if (m == null) m = findMethod(i, name, params, seen);
        return m;
    }

    /** "(Ljava/lang/String;FFI)" ya da tam tanımlayıcı -> parametre sınıfları (dönüş türü yok sayılır). */
    Class<?>[] params(String desc, boolean legacy) throws ClassNotFoundException {
        List<Class<?>> out = new ArrayList<>();
        UnaryOperator<String> map = legacy ? mapper::cls : UnaryOperator.identity();
        int i = desc.indexOf('(') + 1, end = desc.indexOf(')');
        while (i > 0 && i < end) {
            int dims = 0;
            while (desc.charAt(i) == '[') {
                dims++;
                i++;
            }
            char c = desc.charAt(i);
            Class<?> t;
            if (c == 'L') {
                int semi = desc.indexOf(';', i);
                t = cls(map.apply(desc.substring(i + 1, semi).replace('/', '.')));
                i = semi + 1;
            } else {
                t = switch (c) {
                    case 'Z' -> boolean.class;
                    case 'B' -> byte.class;
                    case 'C' -> char.class;
                    case 'S' -> short.class;
                    case 'I' -> int.class;
                    case 'J' -> long.class;
                    case 'F' -> float.class;
                    case 'D' -> double.class;
                    default -> throw new ClassNotFoundException("tanimlayici: " + desc);
                };
                i++;
            }
            for (int d = 0; d < dims; d++) t = java.lang.reflect.Array.newInstance(t, 0).getClass();
            out.add(t);
        }
        return out.toArray(new Class<?>[0]);
    }
}
