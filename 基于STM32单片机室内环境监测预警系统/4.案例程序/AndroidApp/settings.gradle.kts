pluginManagement {
    repositories { google(); mavenCentral(); gradlePluginPortal() }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        maven("https://maven.aliyun.com/repository/google") { content { includeGroupByRegex("androidx\\..*") } }
        google()
        mavenCentral()
    }
}
rootProject.name = "EnvironmentMonitor"
include(":app")
