// The app without screens, for the PC: to try a feed and for the tests. The library is in the folder of the first argument.
#include "../src/app/app.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static volatile sig_atomic_t stopped;
static void stop(int signal) { (void)signal; stopped = 1; }

static bool progress(void *user, int64_t done, int64_t total)
{
    static int64_t shown;
    const char *limit = getenv("STOP_AFTER"); // bytes, for the tests
    (void)user;
    if (done - shown >= 1 << 20 || done < shown) { shown = done; fprintf(stderr, "\r%lld of %lld MB ", (long long)done >> 20, (long long)total >> 20); }
    return !stopped && !(limit && done >= atoll(limit));
}

static int show(const AppReport *r, const char *what)
{
    static const char *const results[] = { "ok", "nothing new", "not a feed", "network", "storage", "unknown" };
    static const char *const nets[] = { "", "", " (no connection)", " (not secure)", " (refused)", " (too large)", " (no space)", " (cancelled)" };
    printf("%s: %s%s, %d added%s%s\n", what, results[r->result], r->result == APP_NETWORK ? nets[r->net] : "", r->added, *r->message ? ": " : "", r->message);
    return r->result != APP_OK && r->result != APP_NOTHING_NEW;
}

static bool each(void *user, const AppReport *r, int done, int total)
{
    char name[40];
    snprintf(name, sizeof name, "%d/%d", done, total);
    *(int *)user |= show(r, name);
    return !stopped;
}

static void list_episodes(const EpisodeList *list)
{
    for (int i = 0; i < list->count; i++) {
        const Episode *e = &list->items[i];
        char day[16] = "?";
        time_t when = (time_t)e->published;
        if (when) strftime(day, sizeof day, "%Y-%m-%d", gmtime(&when));
        printf("%lld\t%s\t%d:%02d\t%s%s%s\t%s\n", (long long)e->id, day, e->duration / 60, e->duration % 60, e->is_new ? "N" : "-", e->file ? "D" : "-", e->played ? "P" : e->position ? "S" : "-", e->title ? e->title : "");
    }
}

int main(int argc, char **argv)
{
    const char *command = argc > 2 ? argv[2] : "", *value = argc > 3 ? argv[3] : NULL;
    App *app = argc > 2 ? app_open(argv[1], getenv("CERTIFICATES")) : NULL;
    AppProgress watch = { progress, NULL };
    int result = 0;
    if (argc > 2 && !app) { fprintf(stderr, "%s cannot be used\n", argv[1]); return 1; }
    signal(SIGINT, stop);

    if (!strcmp(command, "add") && value) { AppReport r = app_subscribe(app, value, watch); result = show(&r, value); }
    else if (!strcmp(command, "feeds")) {
        FeedList list;
        storage_feeds(app_storage(app), &list);
        for (int i = 0; i < list.count; i++) printf("%lld\t%d\t%s\t%s\n", (long long)list.items[i].id, list.items[i].unplayed, list.items[i].title ? list.items[i].title : "", list.items[i].url);
        feed_list_free(&list);
    } else if (!strcmp(command, "refresh")) printf("%d new\n", app_refresh_all(app, (AppProgress){ 0 }, each, &result));
    else if (!strcmp(command, "episodes")) {
        EpisodeList list;
        storage_episodes(app_storage(app), value ? atoll(value) : 0, EPISODES_ALL, 30, 0, &list);
        list_episodes(&list);
        episode_list_free(&list);
    } else if (!strcmp(command, "notes") && value) {
        Episode e;
        if (storage_episode(app_storage(app), atoll(value), &e)) printf("%s\n%s\n%s\n", e.title ? e.title : "", e.audio_url, e.notes ? e.notes : "");
        else result = 1;
        episode_clear(&e);
    } else if (!strcmp(command, "download") && value) { AppReport r = app_download(app, atoll(value), watch); result = show(&r, "download"); }
    else if (!strcmp(command, "delete") && value) result = !app_delete_download(app, atoll(value));
    else if (!strcmp(command, "listened") && argc > 5) result = !app_listened(app, atoll(value), atoi(argv[4]), atoi(argv[5]), argc > 6 ? atoi(argv[6]) : 0, time(NULL));
    else if (!strcmp(command, "heard")) {
        HeardList list;
        const int today = (int)(time(NULL) / 86400);
        storage_heard_feeds(app_storage(app), &list);
        printf("%lld today\n", (long long)storage_heard(app_storage(app), today, today));
        for (int i = 0; i < list.count; i++) printf("%lld\t%s\n", (long long)list.items[i].seconds, list.items[i].title ? list.items[i].title : "-");
        heard_list_free(&list);
    } else if (!strcmp(command, "chapters") && value) {
        ChapterList list;
        app_chapters(app, atoll(value), NULL, &list);
        for (int i = 0; i < list.count; i++) printf("%d\t%s\n", list.items[i].start, list.items[i].title);
        chapter_list_free(&list);
    } else if (!strcmp(command, "search") && value) {
        FoundList list;
        if (getenv("DIRECTORY")) app_directory = getenv("DIRECTORY");
        AppReport r = app_search(app, value, watch, &list);
        result = show(&r, "search");
        for (int i = 0; i < list.count; i++) printf("%s\t%s\t%d\t%s\t%s\n", list.items[i].title, list.items[i].author ? list.items[i].author : "", list.items[i].episodes, list.items[i].url, list.items[i].image ? list.items[i].image : "");
        found_list_free(&list);
    }
    else if (!strcmp(command, "picture") && value) {
        char path[512];
        Net *net = app_new_net(app);
        app_picture_path(app, value, path, sizeof path);
        result = !app_picture_fetch(net, value, path, watch);
        net_free(net);
        if (!result) puts(path);
    } else if (!strcmp(command, "enqueue") && value) result = !storage_queue_add(app_storage(app), atoll(value), QUEUE_LAST);
    else if (!strcmp(command, "queue")) {
        EpisodeList list;
        storage_queue(app_storage(app), &list);
        list_episodes(&list);
        episode_list_free(&list);
    } else if (!strcmp(command, "finished") && value) printf("%lld\n", (long long)app_finished(app, atoll(value), argc > 4));
    else if (!strcmp(command, "remove") && value) result = !app_unsubscribe(app, atoll(value));
    else if (!strcmp(command, "import") && value) { int n = app_import_opml(app, value); printf("%d imported\n", n); result = n < 0; }
    else if (!strcmp(command, "export") && value) result = !app_export_opml(app, value);
    else {
        puts("podcast FOLDER add ADDRESS | feeds | refresh | episodes [FEED] | notes EPISODE | download EPISODE\n"
             "               delete EPISODE | listened EPISODE SECONDS DURATION [HEARD] | heard | chapters EPISODE | search WORDS | remove FEED |\n"
             "               enqueue EPISODE | queue | finished EPISODE [delete] | picture ADDRESS | import FILE.opml | export FILE.opml");
        result = 2;
    }
    app_close(app);
    return result;
}
