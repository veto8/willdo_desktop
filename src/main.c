#include <nappgui.h>

typedef struct _app_t App;

struct _app_t
{
    Window *window;
};

static Panel *i_panel(App *app)
{
    Panel *panel = panel_create();
    Layout *layout = layout_create(1, 1);
    Label *label = label_create();

    label_text(label, "willdo_desktop");
    layout_label(layout, label, 0, 0);
    layout_hsize(layout, 0, 520);
    layout_vsize(layout, 0, 360);
    layout_margin(layout, 12);
    panel_layout(panel, layout);
    unref(app);
    return panel;
}

static void i_OnClose(App *app, Event *e)
{
    osapp_finish();
    unref(app);
    unref(e);
}

static App *i_create(void)
{
    App *app = heap_new0(App);
    Panel *panel = i_panel(app);

    app->window = window_create(ekWINDOW_STD);
    window_panel(app->window, panel);
    window_title(app->window, "willdo_desktop");
    window_origin(app->window, v2df(400, 200));
    window_OnClose(app->window, listener(app, i_OnClose, App));
    window_show(app->window);
    return app;
}

static void i_destroy(App **app)
{
    window_destroy(&(*app)->window);
    heap_delete(app, App);
}

#include <osapp/osmain.h>
osmain(i_create, i_destroy, "", App)
