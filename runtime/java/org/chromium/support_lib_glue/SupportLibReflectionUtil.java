package org.chromium.support_lib_glue;

import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Executor;

/**
 * The WebView side of the androidx.webkit support library (AnantPlay for Mac, 2026-11-29).
 *
 * androidx.webkit asks the WebView implementation what it supports by loading this class from
 * WebView.getWebViewClassLoader() and calling createWebViewProviderFactory() (WebViewGlueCommunicator). The class was
 * missing here, so every WebViewFeature.isFeatureSupported(...) answered false.
 *
 * Two features are served. DOCUMENT_START_SCRIPT (WebViewCompat.addDocumentStartJavaScript) is a WKUserScript in every
 * frame. PROXY_OVERRIDE (ProxyController.setProxyOverride / clearProxyOverride) is the WKWebView data store's proxy
 * configuration. An app that sends its own requests through a proxy and could not send the WebView's the
 * same way had the two leave from different addresses: AnantPlay's player (through WARP) was refused with 403 by a
 * stream server that had given the link to the page (direct).
 *
 * The objects are InvocationHandlers because the app's copy of the boundary interfaces is not ours to implement: the
 * support library wraps each handler in a Proxy of its own interface and we answer by method name.
 */
public final class SupportLibReflectionUtil {
    private SupportLibReflectionUtil() {}

    /** androidx.webkit.internal.WebViewGlueCommunicator calls this by reflection. */
    public static InvocationHandler createWebViewProviderFactory() { return FACTORY; }

    /** WebViewProviderFactoryBoundaryInterface. The numbered name is the one the library looks for. */
    private static final InvocationHandler FACTORY = (proxy, m, a) -> switch (m.getName()) {
        case "getSupportedFeatures" -> new String[]{"PROXY_OVERRIDE", "PROXY_OVERRIDE:3",
                "DOCUMENT_START_SCRIPT", "DOCUMENT_START_SCRIPT:1"};
        case "getProxyController" -> SupportLibReflectionUtil.PROXY;
        case "createWebView" -> webView((android.webkit.WebView) a[0]);
        default -> objectMethod(proxy, m, a, "WebViewProviderFactory");
    };

    /** ProxyControllerBoundaryInterface: setProxyOverride(String[][] rules, String[] bypass, Runnable listener,
     *  Executor executor[, boolean reverseBypass]) and clearProxyOverride(Runnable listener, Executor executor). */
    private static final InvocationHandler PROXY = (proxy, m, a) -> {
        switch (m.getName()) {
            case "setProxyOverride": {
                String host = null;
                int port = 0;
                // A rule is {scheme filter, "host:port" or "scheme://host:port"}; the first proxy named is used for
                // every scheme (WKWebView takes one proxy for the whole data store).
                for (String[] rule : (String[][]) a[0]) {
                    String url = rule.length > 1 ? rule[1] : null;
                    if (url == null) continue;
                    int at = url.indexOf("://");
                    if (at >= 0) { if (!url.startsWith("http")) continue; url = url.substring(at + 3); }
                    int colon = url.lastIndexOf(':');
                    if (colon <= 0) continue;
                    try { port = Integer.parseInt(url.substring(colon + 1).replace("/", "")); } catch (NumberFormatException e) { continue; }
                    host = url.substring(0, colon);
                    break;
                }
                // Names only: a data store's proxy takes domains to leave out, not address ranges.
                List<String> skip = new ArrayList<>(List.of("localhost", "127.0.0.1", "local"));
                for (String b : (String[]) a[1]) {
                    if (b == null || b.contains("/") || b.startsWith("<")) continue;
                    skip.add(b.startsWith("*.") ? b.substring(2) : b);
                }
                android.webkit.WebView.macapkSetProxyOverride(host, port, skip.toArray(new String[0]));
                ((Executor) a[3]).execute((Runnable) a[2]);
                return null;
            }
            case "clearProxyOverride":
                android.webkit.WebView.macapkSetProxyOverride(null, 0, new String[0]);
                ((Executor) a[1]).execute((Runnable) a[0]);
                return null;
            default:
                return objectMethod(proxy, m, a, "ProxyController");
        }
    };

    /** WebViewProviderBoundaryInterface for one WebView: addDocumentStartJavaScript(String script, String[] allowedOrigins)
     *  runs the script at document start in every frame (the origin rules are not applied: the one app here passes "*").
     *  It returns a ScriptHandlerBoundaryInterface, whose remove() is not served (the script stays for the view's life). */
    private static InvocationHandler webView(final android.webkit.WebView view) {
        return (proxy, m, a) -> switch (m.getName()) {
            case "addDocumentStartJavaScript" -> {
                view.macapkAddDocumentStartScript((String) a[0]);
                yield (InvocationHandler) (p2, m2, a2) -> m2.getName().equals("remove") ? null : objectMethod(p2, m2, a2, "ScriptHandler");
            }
            default -> objectMethod(proxy, m, a, "WebViewProvider");
        };
    }

    private static Object objectMethod(Object proxy, Method m, Object[] a, String what) {
        switch (m.getName()) {
            case "toString": return "macapk " + what;
            case "hashCode": return System.identityHashCode(proxy);
            case "equals": return proxy == a[0];
            default: throw new UnsupportedOperationException("androidx.webkit " + what + "." + m.getName() + " is not supported here");
        }
    }
}
