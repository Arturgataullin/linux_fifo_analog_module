#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/cdev.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/minmax.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/ioctl.h>

#define DEVICE_COUNT 1
#define CDEV_NAME "fifo_analog"
#define CLASS_NAME "fifo_class"
#define BUF_SIZE 4

#define FIFO_BUF_IS_EMPTY(dev) \
	((dev)->tail - (dev)->head) == 0 \

#define FIFO_BUF_IS_FULL(dev) \
        ((dev)->tail - (dev)->head) == BUF_SIZE \

//struct for fifo analog cdev

struct fifo_cdev {
	struct mutex lock;

	char* buf;
	size_t head;
	size_t tail;
	size_t size;	

	wait_queue_head_t* read_queue;	
	wait_queue_head_t* write_queue;
};

void clear_fifo(struct fifo_cdev* fifo) {
        if (!fifo) return;
        kfree(fifo->buf);
	mutex_destroy(fifo->lock);
        kfree(fifo);
}

struct fifo_cdev* fifo_init() {
        struct fifo_cdev* fifo = kzalloc(sizeof(struct fifo_cdev), GFP_KERNEL);
        if (!fifo) return NULL;
        char* buf = kzalloc(sizeof(char) * BUF_SIZE);
        if (!buf) {
                kfree(fifo);
                return NULL;
        }
        init_waitqueue_head(&dev->read_queue);
        init_waitqueue_head(&dev->write_queue);
        fifo->buf = buf;
        fifo->size = BUF_SIZE;
	mutex_init(dev->lock);
        return fifo;
}

static atomic_t already_open = ATOMIC_INIT(0);
static DECLARE_WAIT_QUEUE_HEAD(waitq);
static struct fifo_cdev* fifo_cdev;

static int fifo_open(struct inode* inode, struct file* file) {
	if ((file->f_flags & O_NONBLOCK) && atomic_read(&already_open)) { //обработка откр с неблок флагом
		return -EAGAIN;
	}

	try_module_get(THIS_MODULE); //защита от случайного удаления модуля, пока он используется

	while (atomic_cmpxchg(&already_open, 0, 1)) {
		int is_sig;

		//проверям, неблокируемый ли сигнал, если да, завершаем проц
		if (wait_event_interruptible(waitq, !atomic_read(&already_open))) {
			return -ERESTARTSYS;
		}
		
		//устревший способ проверки на неблокирующий сигнал(из методички), заменил на проверку возв знач wait_ev_interrupt
		/*for (int i = 0; i < _NSIG_WORDS && !is_sig; i++) {
			is_sig = current->pending.signal.sig[i] & ~current->blocked.sig[i];
		}
			
		if (is_sig) {
			module_put(THIS_MODULE); //пропускаем fifo_close, поэтому нужно уменьшить счетчик использований
			return -EINTR;
		}*/ 
	
	}	

	return 0;
}

static int fifo_close(struct inode* inode, struct file* file) {
	atomic_set(&already_open, 0);
	wake_up(&waitq);
	module_put(THIS_MODULE);
	return 0;
}

static int fifo_read(struct file* file, char __user *buf, size_t count, loff_t *offset) {
	struct fifo_cdev *dev = fifo_cdev; 
	int bytes_read = 0, err = 0;

	while (FIFO_BUF_IS_EMPTY(dev)) {
		if (wait_event_interruptible(dev->read_queue, !FIFO_BUF_IS_EMPTY(dev))) {
			return -ERESTARTSYS;
		}
	}

	if (mutex_lock_interruptible(&dev->lock)) {
		return -ERESTARTSYS;
	}	
	
	while (bytes_read < count && (dev->tail - dev->head) > 0 ) {
		size_t chunk = min(count, dev->tail - dev->head);

		if (copy_to_user(buf, dev->buf + buf->head, chunk)) {
			err = -EFAULT;
			break;
		}
		dev->head += chunk;
		bytes_read += chunk;
	}

	if (bytes_read > 0) {
		wake_up_interruptible(&dev->write_queue);
	}

	mutex_unlock(&dev->lock);

	if (err) return err;

	return byted_read;
}

static int fifo_write(struct file* file, char __user *buf, size_t count, loff_t *offset) {
	struct fifo_cdev *dev = fifo_cdev;
	int bytes_write = 0, err = 0;

	while (FIFO_BUF_IS_FULL(dev)) {
		if (wait_event_interruptible(dev->write_queue, !FIFO_BUF_IS_FULL(dev))) {
			return -ERESTARTSYS;
		}
	}

	if (mutex_lock_interruptible(&dev->lock)) {
                return -ERESTARTSYS;
        }

	while (bytes_write < count && (dev->tail - dev->head) > 0) {
		int chunk = min(tail - head, count);
		if (copy_from_user(dev->buf + dev->tail, buf, chunk)) {
			err = -EFAULT;
                        break;
		}
		bytes_write += chunk;
		dev->tail += chunk;
	}

	if (bytes_write > 0) {
                wake_up_interruptible(&dev->read_queue);
        }

	mutex_unlock(&dev->lock);
	
	if (err) return err;

	return bytes_write;

}

struct file_operations fops = {
	.owner = THIS_MODULE,
	.open = fifo_open,
	.close = fifo_close,
	.read = fifo_read,
	.write = fifo_write
};

static dev_t dev_nums; //major minor pair struct
static struct class *fifo_class; //благодаря ему автоматически создается файл устр в /dev
static struct device* fifo_device; //каждое устройства в linux представлено таким объектом
static struct cdev cdev; //главный файл символьного устр., связываю major номер и fops

static struct fifo_cdev* fifo_cdev;

int __init fifo_init() {
	int error;
	int alloc_res = alloc_chardev_region(&dev_nums, 0, DEVICE_COUNT, CDEV_NAME); //регитсрую major и minor номеры в ядре
	if (alloc_res < 0) {
		pr_info("failed to allocate device number\n");
		error = alloc_res;
		goto unregister;
	}
	
	fifo_class = class_create(THIS_MODULE, CLASS_NAME);
	if (IS_ERR(fifo_class)) { //IS_ERR макросс для проверки создания классов модулей
		pr_info("failed to create device class\n");
		error = PTR_ERROR(fifo_class);
		goto unregister;
	}

	cdev_init(&cdev, &fops);
	int add_res = cdev_add(&cdev, MAJOR(dev_nums), DEVICE_COUNT);
	if (add_res < 0) {
		pr_info("failed to create class\n");
		error = add_res;
		goto class_clear;
	}

	fifo_device = device_create(fifo_class, NULL, MAJOR(dev_nums), NULL, DEVICE_NAME);
	if (IS_ERR(fifo_device)) {
		pr_info("failed to create device\n");
		error = PTR_ERROR(fifo_device);
		goto cdev_clear;
	}

	fifo_cdev = fifo_init();
	if (!fifo_cdev) {
		pr_info("failed to create fifo\n");
                error = -ENOMEM;
                goto cdev_clear;
	}

	pr_info("fifo module loaded\n");
	return 0;

cdev_clear:
	cdev_del(&cdev);
class_clear:
	class_destroy(fifo_class);
unregister:
	unregister_chrdev_region(MAJOR(dev_nums), DEVICE_COUNT);
	return error;

}


void __exit fifo_exit() {
	if (dev) {
		device_destroy(class, MAJOR(dev_nums));
		cdev_del(&cdev);
		class_destroy(class);
		unregister_chrdev_region(MAJOR(dev_nums), DEVICE_COUNT);
		fifo_clear();
	}
	pr_info("fifo module unloaded\n");
}

module_init(fifo_init);
module_exit(fifo_exit);
MODULE_LICENSE("GPL");
